#include "pci.h"
#include "../arch/arch.h"
#include "../mutex.h"
#include "ata.h"
#include "serial.h"

/* Keep legacy positions first, then append PCI native IDE channels. */
typedef struct { uint16_t base, control; } ata_channel_t;
static ata_channel_t channels[ATA_DRIVE_COUNT / 2] = {
    {0x1F0, 0x3F6}, {0x170, 0x376}
};
static unsigned channel_count = 2;
static int controllers_scanned;
static uint8_t drive_state[ATA_DRIVE_COUNT];
static uint8_t drive_is_atapi[ATA_DRIVE_COUNT];
static uint32_t drive_sectors[ATA_DRIVE_COUNT];
static uint32_t drive_block_size[ATA_DRIVE_COUNT];
static unsigned ata_drive;
static uint8_t atapi_block[2048] __attribute__((aligned(16)));

static uint32_t irq_save(void) { return arch_irq_save(); }
static void irq_restore(uint32_t flags) { arch_irq_restore(flags); }
static uint32_t pci_read(uint32_t address) {
    return pci_config_read32(address >> 16, (address >> 11) & 31,
                             (address >> 8) & 7, address & 0xFC);
}
static void ata_find_controllers(void) {
    if (controllers_scanned) return;
    controllers_scanned = 1;
    unsigned ide = 0, ahci = 0;
    for (uint32_t index = 0; index < pci_device_count(); index++) {
        const pci_device_t* dev = pci_device_at(index);
        unsigned bus = dev->bus, slot = dev->slot, fn = dev->function;
        uint32_t address = 0x80000000u | (bus << 16) | (slot << 11) | (fn << 8);
        uint32_t flags = irq_save();
        uint32_t id = pci_read(address);
        if ((id & 0xFFFF) == 0xFFFF) { irq_restore(flags); continue; }
        uint32_t cls = pci_read(address | 8);
        if ((cls >> 16) == 0x0106) ahci++;
        if ((cls >> 16) != 0x0101) { irq_restore(flags); continue; }
        ide++;
        uint8_t interface = cls >> 8;
        for (unsigned ch = 0; ch < 2; ch++) {
            if (!(interface & (1u << (ch * 2)))) continue;
            uint32_t bar = pci_read(address | (0x10 + ch * 8));
            uint32_t ctl = pci_read(address | (0x14 + ch * 8));
            if (!(bar & 1) || !(ctl & 1) || (bar & ~3u) == 0 ||
                (ctl & ~3u) == 0 || bar > 0xFFFF || ctl > 0xFFFD) continue;
            uint16_t base = bar & ~3u, control = (ctl & ~3u) + 2;
            unsigned i = 0;
            while (i < channel_count && channels[i].base != base) i++;
            if (i == channel_count && channel_count < ATA_DRIVE_COUNT / 2)
                channels[channel_count++] = (ata_channel_t){base, control};
        }
        uint16_t command = pci_read(address | 4);
        pci_config_write16(bus, slot, fn, 4, command | 1);
        irq_restore(flags);

    }
    debug_print("[ATA] IDE channels: "); debug_hex(channel_count); debug_print("\n");
    if (!ide && ahci) debug_print("[ATA] AHCI controller detected; AHCI is not supported by this PIO driver.\n");
}
static uint16_t ata_base;
static uint16_t ata_control;
static uint8_t ata_device;
static int ata_selected;

#define ATA_DATA         (ata_base + 0)
#define ATA_FEATURES     (ata_base + 1)
#define ATA_SECTOR_COUNT (ata_base + 2)
#define ATA_LBA_LOW      (ata_base + 3)
#define ATA_LBA_MID      (ata_base + 4)
#define ATA_LBA_HIGH     (ata_base + 5)
#define ATA_DRIVE_SELECT (ata_base + 6)
#define ATA_COMMAND      (ata_base + 7)
#define ATA_STATUS       (ata_base + 7)

#define ATA_STATUS_BSY  0x80
#define ATA_STATUS_DRQ  0x08
#define ATA_STATUS_ERR  0x01
#define ATA_STATUS_DF   0x20

#define ATA_CMD_READ_PIO   0x20
#define ATA_CMD_WRITE_PIO  0x30
#define ATA_CMD_PACKET     0xA0
#define ATA_CMD_IDENTIFY_PACKET 0xA1

#define ATAPI_BLOCK_MAX 2048u
#define ATAPI_READ_BLOCKS 16u

/* Early boot has IRQs disabled and the PIT in mode 3 at 100 Hz.
 * Accumulate its latched phase (mode 3 decrements by two) instead of using
 * a CPU-speed-dependent loop. After scheduler startup use its clock. */
static uint32_t ata_pit_count(void) {
    uint32_t flags = irq_save();
    outb(0x43, 0);
    uint32_t count = inb(0x40);
    count |= (uint32_t)inb(0x40) << 8;
    irq_restore(flags);
    return count;
}
static uint64_t ata_now(void) {
    uint32_t flags = irq_save();
    uint64_t now = scheduler_clock();
    irq_restore(flags);
    return now;
}
/* phase: 0=ready for I/O, 1=data, 2=completion, 3=idle for IDENTIFY.
 * Old ERR is ignored before a new command; ATAPI need not assert DRDY. */
static int ata_wait(unsigned phase, uint32_t timeout_ms) {
    // 30 seconds is too long for probing empty slots; cap probe timeouts
    uint32_t max_iterations = (timeout_ms > 1000 ? 1000 : timeout_ms) * 5000;

    for (uint32_t iter = 0; iter < max_iterations; iter++) {
        uint8_t status = inb(ATA_STATUS);

        // Floating bus (nothing connected or open line)
        if (status == 0xFF || status == 0x7F) return 0;

        if (!(status & ATA_STATUS_BSY)) {
            if ((phase == 1 || phase == 2) &&
                (status & (ATA_STATUS_ERR | ATA_STATUS_DF))) return 0;

            if (phase == 1) {
                if (status & ATA_STATUS_DRQ) return 1;
            } else if (!(status & ATA_STATUS_DRQ) && status &&
                       (phase == 2 || phase == 3 || (status & 0x40))) return 1;
        }

        // Small 1us delay per check
        outb(0x80, 0);
        __asm__ volatile ("pause");
    }

    debug_print("[ATA] Timeout, status: "); debug_hex(inb(ATA_STATUS)); debug_print("\n");
    return 0;
}

static void ata_delay_400ns(void) {
    inb(ata_control);
    inb(ata_control);
    inb(ata_control);
    inb(ata_control);
}

static uint32_t atapi_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static int atapi_packet(const uint8_t* cdb, uint8_t* data, uint32_t bytes) {
    uint16_t limit = bytes > 0xFFFFu ? 0xFFFFu : (uint16_t)bytes;
    outb(ATA_FEATURES, 0);
    outb(ATA_SECTOR_COUNT, 0);
    outb(ATA_LBA_LOW, 0);
    outb(ATA_LBA_MID, (uint8_t)limit);
    outb(ATA_LBA_HIGH, (uint8_t)(limit >> 8));
    outb(ATA_COMMAND, ATA_CMD_PACKET);
    if (!ata_wait(1, 100)) return 0;

    const uint16_t* command = (const uint16_t*)cdb;
    for (unsigned i = 0; i < 6; i++) outw(ATA_DATA, command[i]);

    if (!ata_wait(1, 5000)) return 0;
    uint16_t* words = (uint16_t*)data;
    for (uint32_t i = 0; i < (bytes + 1) / 2; i++) words[i] = inw(ATA_DATA);
    ata_delay_400ns();
    return ata_wait(2, 5000);
}

static int atapi_identify(unsigned drive) {
    outb(ATA_SECTOR_COUNT, 0);
    outb(ATA_LBA_LOW, 0);
    outb(ATA_LBA_MID, 0);
    outb(ATA_LBA_HIGH, 0);
    outb(ATA_COMMAND, ATA_CMD_IDENTIFY_PACKET);
    ata_delay_400ns();
    if (!ata_wait(1, 100)) return 0;
    for (unsigned i = 0; i < 256; i++) (void)inw(ATA_DATA);
    ata_delay_400ns();
    if (!ata_wait(2, 100)) return 0;

    uint8_t cdb[12] = {0};
    uint8_t capacity[8];
    cdb[0] = 0x25;
    if (!atapi_packet(cdb, capacity, sizeof(capacity))) return 0;

    uint32_t last_block = atapi_be32(capacity);
    uint32_t size = atapi_be32(capacity + 4);
    if (last_block == 0xFFFFFFFFu || !size || size > ATAPI_BLOCK_MAX ||
        (size & 511u)) return 0;
    uint32_t blocks = last_block + 1;
    drive_block_size[drive] = size;
    drive_sectors[drive] = blocks * (size / 512u);
    return 1;
}

static int atapi_read_blocks(uint32_t block, uint16_t count, uint8_t* buffer) {
    uint8_t cdb[12] = {0};
    cdb[0] = 0x28;
    cdb[2] = (uint8_t)(block >> 24);
    cdb[3] = (uint8_t)(block >> 16);
    cdb[4] = (uint8_t)(block >> 8);
    cdb[5] = (uint8_t)block;
    cdb[7] = (uint8_t)(count >> 8);
    cdb[8] = (uint8_t)count;
    return atapi_packet(cdb, buffer, (uint32_t)count * drive_block_size[ata_drive]);
}

static int atapi_read_sectors(uint32_t lba, uint8_t count, uint8_t* buffer) {
    if (!ata_selected || !drive_is_atapi[ata_drive] || !count) return 0;
    uint32_t size = drive_block_size[ata_drive];
    if (!size) return 0;
    if (lba >= drive_sectors[ata_drive] || count > drive_sectors[ata_drive] - lba) return 0;

    uint64_t offset = (uint64_t)lba * 512u;
    uint32_t bytes = (uint32_t)count * 512u;
    uint8_t* out = buffer;
    while (bytes) {
        uint32_t block = (uint32_t)(offset / size);
        uint32_t within = (uint32_t)(offset % size);
        if (!within && bytes >= size) {
            uint32_t blocks = bytes / size;
            if (blocks > ATAPI_READ_BLOCKS) blocks = ATAPI_READ_BLOCKS;
            if (!atapi_read_blocks(block, (uint16_t)blocks, out)) return 0;
            uint32_t done = blocks * size;
            out += done;
            bytes -= done;
            offset += done;
            continue;
        }
        if (!atapi_read_blocks(block, 1, atapi_block)) return 0;
        uint32_t chunk = size - within;
        if (chunk > bytes) chunk = bytes;
        for (uint32_t i = 0; i < chunk; i++) out[i] = atapi_block[within + i];
        out += chunk;
        bytes -= chunk;
        offset += chunk;
    }
    return 1;
}

int ata_is_atapi(unsigned drive) {
    return drive < ATA_DRIVE_COUNT && drive_is_atapi[drive];
}

int ata_select_drive(unsigned drive) {
    MUTEX_GUARD(filesystem_mutex);
    ata_selected = 0;
    if (drive >= ATA_DRIVE_COUNT) return 0;
    ata_find_controllers();
    if (drive / 2 >= channel_count || drive_state[drive] == 2) return 0;

    ata_base = channels[drive / 2].base;
    ata_control = channels[drive / 2].control;
    ata_device = (drive & 1) << 4;
    ata_drive = drive;

    /* This is a polling driver; do not leave disk IRQs pending. */
    outb(ata_control, 2);
    outb(ATA_DRIVE_SELECT, 0xA0 | ata_device);
    ata_delay_400ns();

    uint8_t status = inb(ATA_STATUS);
    /* Immediate cancel on missing/floating hardware */
    if (status == 0 || status == 0xFF || status == 0x7F) {
        drive_state[drive] = 2; /* Mark dead/unpopulated */
        return 0;
    }

    /* Wait up to 50ms for BSY to clear on drive select */
    if (!ata_wait(3, 50)) {
        debug_print("[ATA] select timeout on "); debug_hex(drive); debug_print("\n");
        drive_state[drive] = 2;
        return 0;
    }

    if (!drive_state[drive]) {
        uint8_t signature_mid = inb(ATA_LBA_MID);
        uint8_t signature_high = inb(ATA_LBA_HIGH);
        if (signature_mid == 0x14 && signature_high == 0xEB) {
            if (!atapi_identify(drive)) {
                drive_state[drive] = 2;
                debug_print("[ATAPI] Optical drive did not identify.\n");
                return 0;
            }
            drive_is_atapi[drive] = 1;
            drive_state[drive] = 1;
            debug_print("[ATAPI] Drive "); debug_hex(drive);
            debug_print(" at I/O "); debug_hex(ata_base);
            debug_print(", sectors: "); debug_hex(drive_sectors[drive]);
            debug_print("\n");
            ata_selected = 1;
            return 1;
        }

        uint16_t identify[256];
        outb(ATA_SECTOR_COUNT, 0);
        outb(ATA_LBA_LOW, 0);
        outb(ATA_LBA_MID, 0);
        outb(ATA_LBA_HIGH, 0);
        outb(ATA_COMMAND, 0xEC); /* IDENTIFY DEVICE, rejects ATAPI devices. */
        ata_delay_400ns();

        /* Give drive up to 100ms to assert DRQ for IDENTIFY data */
        if (ata_wait(1, 100)) {
            for (unsigned i = 0; i < 256; i++) identify[i] = inw(ATA_DATA);
            ata_delay_400ns();

            /* Verify completion and LBA support */
            if (!ata_wait(2, 100) || !(identify[49] & (1u << 9)) ||
                ((identify[106] & 0xD000) == 0x5000 &&
                 (identify[117] != 256 || identify[118]))) {
                drive_state[drive] = 2;
                debug_print("[ATA] Unsupported disk (requires LBA and 512-byte sectors).\n");
                return 0;
            }

            drive_sectors[drive] = identify[60] | ((uint32_t)identify[61] << 16);
            if (!drive_sectors[drive]) {
                drive_state[drive] = 2;
                return 0;
            }

            drive_state[drive] = 1;
            debug_print("[ATA] Disk "); debug_hex(drive);
            debug_print(" at I/O "); debug_hex(ata_base); debug_print("\n");
            ata_selected = 1;
            return 1;
        }

        if (atapi_identify(drive)) {
            drive_is_atapi[drive] = 1;
            drive_state[drive] = 1;
            debug_print("[ATAPI] Drive "); debug_hex(drive);
            debug_print(" at I/O "); debug_hex(ata_base);
            debug_print(", sectors: "); debug_hex(drive_sectors[drive]);
            debug_print("\n");
            ata_selected = 1;
            return 1;
        }

        drive_state[drive] = 2;
        return 0;
    }

    ata_selected = 1;
    return 1;
}

uint32_t ata_get_sector_count(void) {
    MUTEX_GUARD(filesystem_mutex);
    return ata_selected ? drive_sectors[ata_drive] : 0;
}

static int ata_prepare(uint32_t lba, uint8_t sector_count) {
    if (!ata_selected || !sector_count || lba > 0x0FFFFFFFu ||
        sector_count - 1u > 0x0FFFFFFFu - lba ||
        lba >= drive_sectors[ata_drive] ||
        sector_count > drive_sectors[ata_drive] - lba) return 0;
    outb(ATA_DRIVE_SELECT, 0xE0 | ata_device | ((lba >> 24) & 0x0F));
    ata_delay_400ns();
    return ata_wait(0, 30000);
}

int ata_read_sectors(uint32_t lba, uint8_t sector_count, uint8_t* buffer) {
    MUTEX_GUARD(filesystem_mutex);
    if (ata_selected && drive_is_atapi[ata_drive])
        return atapi_read_sectors(lba, sector_count, buffer);
    if (!ata_prepare(lba, sector_count)) return 0;
    outb(ATA_FEATURES, 0x00);
    outb(ATA_SECTOR_COUNT, sector_count);
    outb(ATA_LBA_LOW,  (uint8_t)(lba & 0xFF));
    outb(ATA_LBA_MID,  (uint8_t)((lba >> 8) & 0xFF));
    outb(ATA_LBA_HIGH, (uint8_t)((lba >> 16) & 0xFF));
    outb(ATA_COMMAND,  ATA_CMD_READ_PIO);

    uint16_t* ptr = (uint16_t*)buffer;
    for (int s = 0; s < sector_count; s++) {
        ata_delay_400ns();
        if (!ata_wait(1, 30000)) return 0;

        uint32_t words = 256;
        __asm__ volatile ("cld; rep insw" : "+D"(ptr), "+c"(words) : "d"((uint16_t)ATA_DATA) : "memory");
    }
    ata_delay_400ns();
    return ata_wait(2, 30000);
}

int ata_write_sectors(uint32_t lba, uint8_t sector_count, const uint8_t* buffer) {
    MUTEX_GUARD(filesystem_mutex);
    if (ata_selected && drive_is_atapi[ata_drive]) return 0;
    if (!ata_prepare(lba, sector_count)) return 0;
    outb(ATA_FEATURES, 0x00);
    outb(ATA_SECTOR_COUNT, sector_count);
    outb(ATA_LBA_LOW,  (uint8_t)(lba & 0xFF));
    outb(ATA_LBA_MID,  (uint8_t)((lba >> 8) & 0xFF));
    outb(ATA_LBA_HIGH, (uint8_t)((lba >> 16) & 0xFF));
    outb(ATA_COMMAND,  ATA_CMD_WRITE_PIO);

    const uint16_t* ptr = (const uint16_t*)buffer;
    for (int s = 0; s < sector_count; s++) {
        ata_delay_400ns();
        if (!ata_wait(1, 30000)) return 0;

        for (unsigned i = 0; i < 256; i++) outw(ATA_DATA, *ptr++);
    }


    ata_delay_400ns();
    if (!ata_wait(2, 30000)) return 0;
    outb(ATA_COMMAND, 0xE7);
    ata_delay_400ns();
    return ata_wait(2, 30000);
}
