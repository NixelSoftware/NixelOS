#include "types.h"
#include "s5l_sdio.h"
#include "s5l_timer.h"
#include "arch/arch.h"

#define SDIO_BASE 0x38D00000u

#define SDIO_CTRL    0x00u
#define SDIO_DCTRL   0x04u
#define SDIO_CMD     0x08u
#define SDIO_ARGU    0x0Cu
#define SDIO_STATE   0x10u
#define SDIO_STAC    0x14u
#define SDIO_DSTA    0x18u
#define SDIO_FSTA    0x1Cu
#define SDIO_RESP0   0x20u
#define SDIO_CLKDIV  0x30u
#define SDIO_CSR     0x34u
#define SDIO_IRQ     0x38u
#define SDIO_IRQMASK 0x3Cu
#define SDIO_BADDR   0x44u
#define SDIO_BLKLEN  0x48u
#define SDIO_NUMBLK  0x4Cu

#define CLOCK_GATES_CL2 0x3C500048u
#define SDIO_GATE_BIT   11u

#define SDIO_SPIN_LIMIT 4000000u

#define CCCR_VERSION  0x00u
#define CCCR_CAPS     0x08u

#define FUNC_STATUS   0x20u
#define FUNC_RD_BASE  0x10u
#define SCRATCH_REG   0x34u
#define FW_STATUS_REG 0x40u

#define STATUS_IO_RDY 0x08u
#define STATUS_DL_RDY 0x01u

#define FW_STATUS_OK  0xFEDCu

extern const uint8_t wifi_fw_helper_start[];
extern const uint8_t wifi_fw_helper_end[];
extern const uint8_t wifi_fw_main_start[];
extern const uint8_t wifi_fw_main_end[];

static uint32_t transfer_block_size = 32;

static inline void sdio_store(uint32_t offset, uint32_t value) {
    *(volatile uint32_t*)(SDIO_BASE + offset) = value;
}

static inline uint32_t sdio_load(uint32_t offset) {
    return *(volatile uint32_t*)(SDIO_BASE + offset);
}

static void cache_flush(void) {
    __asm__ volatile ("mcr p15, 0, %0, c7, c14, 0" : : "r"(0) : "memory");
    arch_dsb();
}

static int wait_ready(void) {
    for (uint32_t spin = 0; spin < SDIO_SPIN_LIMIT; spin++) {
        if (sdio_load(SDIO_STATE) == 0)
            return 0;
    }
    return -1;
}

static int wait_command_ready(void) {
    for (uint32_t spin = 0; spin < SDIO_SPIN_LIMIT; spin++) {
        if (sdio_load(SDIO_DSTA) & 1u)
            return 0;
    }
    return -1;
}

static int execute_command(void) {
    sdio_store(SDIO_CMD, sdio_load(SDIO_CMD) | (1u << 31));

    int sent = 0;
    for (uint32_t spin = 0; spin < SDIO_SPIN_LIMIT; spin++) {
        if ((sdio_load(SDIO_DSTA) >> 2) & 1u) {
            sent = 1;
            break;
        }
    }
    if (!sent)
        return -1;

    for (uint32_t spin = 0; spin < SDIO_SPIN_LIMIT; spin++) {
        if (((sdio_load(SDIO_STATE) >> 4) & 7u) == 0)
            break;
    }

    return (int)(sdio_load(SDIO_DSTA) >> 15);
}

static void clear_state(void) {
    sdio_store(SDIO_STAC, sdio_load(SDIO_DSTA));
}

static int read_byte(int function, uint32_t address, uint8_t* out) {
    if (wait_ready())
        return -1;

    clear_state();

    uint32_t arg = ((uint32_t)function << 28) | (address << 9);
    sdio_store(SDIO_ARGU, arg);
    sdio_store(SDIO_CMD, 0x34u | (2u << 6) | (5u << 16));

    if (wait_command_ready())
        return -1;
    if (execute_command() != 0)
        return -1;

    uint32_t response = sdio_load(SDIO_RESP0);
    if (((response >> 8) & ~0x30u) != 0)
        return -1;

    *out = (uint8_t)response;
    return 0;
}

static int write_byte(int function, uint32_t address, uint8_t value) {
    if (wait_ready())
        return -1;

    clear_state();

    uint32_t arg = 0x80000000u | (uint32_t)value |
                   ((uint32_t)function << 28) | (address << 9);
    sdio_store(SDIO_ARGU, arg);
    sdio_store(SDIO_CMD, 0x34u | (2u << 6) | (5u << 16));

    if (wait_command_ready())
        return -1;
    if (execute_command() != 0)
        return -1;

    uint32_t response = sdio_load(SDIO_RESP0);
    if (((response >> 8) & ~0x30u) != 0)
        return -1;

    return 0;
}

static int write_blocks(uint32_t address, const void* buffer, int bytes) {
    if (bytes <= 0 || (bytes % (int)transfer_block_size) != 0)
        return -1;
    if (((uint32_t)buffer & 3u) != 0)
        return -1;

    if (wait_ready())
        return -1;

    clear_state();

    sdio_store(SDIO_BADDR, (uint32_t)buffer);
    sdio_store(SDIO_BLKLEN, transfer_block_size);
    sdio_store(SDIO_NUMBLK, (uint32_t)(bytes / (int)transfer_block_size));
    sdio_store(SDIO_CTRL, sdio_load(SDIO_CTRL) | 0x8000u);
    sdio_store(SDIO_DCTRL, 3u);
    sdio_store(SDIO_DCTRL, 0u);
    sdio_store(SDIO_IRQMASK, sdio_load(SDIO_IRQMASK) & ~3u);

    uint32_t arg = 0x80000000u | (1u << 28) | (address << 9) | 0x08000000u |
                   (uint32_t)(bytes / (int)transfer_block_size);
    sdio_store(SDIO_ARGU, arg);
    sdio_store(SDIO_CMD, 0x35u | (3u << 6) | (1u << 8) | (5u << 16));

    if (wait_command_ready())
        return -1;

    int status = execute_command();
    if ((status & 0xF) != 0)
        return -1;

    uint32_t response = sdio_load(SDIO_RESP0);
    if (((response >> 8) & ~0x30u) != 0)
        return -1;

    clear_state();

    cache_flush();
    sdio_store(SDIO_DCTRL, 0x10u);

    int done = 0;
    for (uint32_t spin = 0; spin < SDIO_SPIN_LIMIT; spin++) {
        if (sdio_load(SDIO_IRQ) & 1u) {
            done = 1;
            break;
        }
    }

    sdio_store(SDIO_IRQ, 1u);
    sdio_store(SDIO_IRQMASK, sdio_load(SDIO_IRQMASK) | 3u);
    uint32_t data_status = sdio_load(SDIO_DSTA);
    cache_flush();
    sdio_store(SDIO_CTRL, sdio_load(SDIO_CTRL) & ~0x8000u);

    if (!done)
        return -1;

    return (int)(data_status >> 15);
}

static int read_word(int function, uint32_t address, uint16_t* out) {
    uint8_t low, high;

    if (read_byte(function, address, &low))
        return -1;
    if (read_byte(function, address + 1, &high))
        return -1;

    *out = (uint16_t)(low | ((uint16_t)high << 8));
    return 0;
}

static void prepare_controller(void) {
    *(volatile uint32_t*)CLOCK_GATES_CL2 &= ~(1u << SDIO_GATE_BIT);

    if ((sdio_load(SDIO_CTRL) & 1u) == 0) {
        sdio_store(SDIO_DCTRL, 0x3u);
        sdio_store(SDIO_DCTRL, 0x0u);
        sdio_store(SDIO_CTRL, 0x1u);
    }
    if (sdio_load(SDIO_CLKDIV) == 0)
        sdio_store(SDIO_CLKDIV, 1u << 7);

    sdio_store(SDIO_STAC, 0xFFFFFFFFu);
    sdio_store(SDIO_IRQ, 0xFFFFFFFFu);
    sdio_store(SDIO_IRQMASK, 0);
    sdio_store(SDIO_CSR, 0);
}

int s5l_sdio_probe(s5l_sdio_info_t* info) {
    if (!info)
        return -1;

    info->present = 0;
    info->cccr = 0;
    info->caps = 0;
    info->ioport = 0;
    info->scratch = 0;
    info->firmware = 0;

    prepare_controller();

    if (read_byte(0, CCCR_VERSION, &info->cccr))
        return -1;

    if (read_byte(0, CCCR_CAPS, &info->caps))
        return -1;

    uint8_t port0, port1, port2;
    if (read_byte(1, 0x00, &port0))
        return -1;
    if (read_byte(1, 0x01, &port1))
        return -1;
    if (read_byte(1, 0x02, &port2))
        return -1;

    info->ioport = (uint32_t)port0 | ((uint32_t)port1 << 8) |
                   ((uint32_t)port2 << 16);

    if (read_word(1, SCRATCH_REG, &info->scratch))
        return -1;
    if (read_word(1, FW_STATUS_REG, &info->firmware))
        return -1;

    info->present = 1;
    return 0;
}

int s5l_sdio_firmware_ready(const s5l_sdio_info_t* info) {
    return info && info->present && info->firmware == FW_STATUS_OK;
}

const char* s5l_sdio_probe_text(void) {
    static char text[128];
    s5l_sdio_info_t info;

    if (s5l_sdio_probe(&info)) {
        const char* failed = "SDIO: card not responding\n";
        int i = 0;
        while (failed[i] && i < (int)sizeof(text) - 1) {
            text[i] = failed[i];
            i++;
        }
        text[i] = 0;
        return text;
    }

    static const char hex[] = "0123456789abcdef";
    char* out = text;
    const char* prefix = "SDIO: cccr=0x";
    while (*prefix)
        *out++ = *prefix++;
    *out++ = hex[(info.cccr >> 4) & 0xF];
    *out++ = hex[info.cccr & 0xF];
    *out++ = ' ';
    const char* caps = "caps=0x";
    while (*caps)
        *out++ = *caps++;
    *out++ = hex[(info.caps >> 4) & 0xF];
    *out++ = hex[info.caps & 0xF];
    *out++ = ' ';
    const char* port = "ioport=0x";
    while (*port)
        *out++ = *port++;
    for (int shift = 20; shift >= 0; shift -= 4)
        *out++ = hex[(info.ioport >> shift) & 0xF];
    *out++ = ' ';
    const char* scratch = "scratch=0x";
    while (*scratch)
        *out++ = *scratch++;
    for (int shift = 12; shift >= 0; shift -= 4)
        *out++ = hex[(info.scratch >> shift) & 0xF];
    *out++ = ' ';
    const char* firmware = "fw=0x";
    while (*firmware)
        *out++ = *firmware++;
    for (int shift = 12; shift >= 0; shift -= 4)
        *out++ = hex[(info.firmware >> shift) & 0xF];
    *out++ = '\n';
    *out = 0;
    return text;
}

static int enable_function(int function) {
    uint8_t value;

    if (read_byte(0, 0x02, &value))
        return -1;
    value |= (uint8_t)(1u << function);
    if (write_byte(0, 0x02, value))
        return -1;

    uint32_t start = s5l_timer_ticks();
    for (;;) {
        if (read_byte(0, 0x03, &value))
            return -1;
        if (value & (1u << function))
            return 0;
        if ((uint32_t)(s5l_timer_ticks() - start) > 200u)
            return -1;
    }
}

static int set_block_size(int function, uint32_t size) {
    uint32_t address = (uint32_t)function * 0x100u + 0x10u;

    if (write_byte(0, address, (uint8_t)(size & 0xFFu)))
        return -1;
    if (write_byte(0, address + 1, (uint8_t)((size >> 8) & 0xFFu)))
        return -1;

    transfer_block_size = size;
    return 0;
}

static int wait_download_ready(void) {
    uint32_t start = s5l_timer_ticks();

    for (;;) {
        uint8_t status;
        if (read_byte(1, FUNC_STATUS, &status))
            return -1;
        if ((status & (STATUS_IO_RDY | STATUS_DL_RDY)) ==
            (STATUS_IO_RDY | STATUS_DL_RDY))
            return 0;
        if ((uint32_t)(s5l_timer_ticks() - start) > 200u)
            return -1;
    }
}

static int upload_helper(uint32_t ioport, const uint8_t* data, uint32_t length) {
    uint8_t chunk[64];

    if (set_block_size(1, 32))
        return -1;

    while (length) {
        if (wait_download_ready())
            return -1;

        uint32_t part = length > 60u ? 60u : length;
        for (int i = 0; i < 64; i++)
            chunk[i] = 0;
        chunk[0] = (uint8_t)(part & 0xFFu);
        chunk[1] = (uint8_t)((part >> 8) & 0xFFu);
        for (uint32_t i = 0; i < part; i++)
            chunk[4 + i] = data[i];

        if (write_blocks(ioport, chunk, 64) != 0x20)
            return -1;

        data += part;
        length -= part;
    }

    for (int i = 0; i < 64; i++)
        chunk[i] = 0;
    if (write_blocks(ioport, chunk, 64) != 0x20)
        return -1;

    return 0;
}

static int upload_main(uint32_t ioport, const uint8_t* data, uint32_t length) {
    uint8_t chunk[512];

    if (set_block_size(1, 32))
        return -1;

    while (length) {
        if (wait_download_ready())
            return -1;

        uint16_t requested;
        if (read_word(1, FUNC_RD_BASE, &requested))
            return -1;
        if (requested == 0 || (requested & 1u))
            return -1;

        uint32_t part = requested > length ? length : requested;
        uint32_t sent = 0;

        while (sent < part) {
            uint32_t piece = part - sent;
            if (piece > sizeof(chunk))
                piece = sizeof(chunk);

            for (uint32_t i = 0; i < sizeof(chunk); i++)
                chunk[i] = 0;
            for (uint32_t i = 0; i < piece; i++)
                chunk[i] = data[sent + i];

            uint32_t blocks = (piece + 31u) / 32u;
            if (write_blocks(ioport, chunk, (int)(blocks * 32u)) != 0x20)
                return -1;

            sent += piece;
        }

        data += part;
        length -= part;
    }

    return 0;
}

int s5l_sdio_upload_firmware(void (*progress)(const char* text)) {
    s5l_sdio_info_t info;

    if (progress)
        progress("SDIO: probing card...\n");

    if (s5l_sdio_probe(&info))
        return -1;

    if (progress)
        progress("SDIO: enabling function 1...\n");
    if (enable_function(1))
        return -1;

    uint32_t ioport = info.ioport;

    if (progress)
        progress("SDIO: uploading helper...\n");
    if (upload_helper(ioport, wifi_fw_helper_start,
                      (uint32_t)(wifi_fw_helper_end - wifi_fw_helper_start)))
        return -1;

    uint32_t start = s5l_timer_ticks();
    for (;;) {
        uint16_t requested;
        if (read_word(1, FUNC_RD_BASE, &requested))
            return -1;
        if (requested != 0)
            break;
        if ((uint32_t)(s5l_timer_ticks() - start) > 200u)
            return -1;
    }

    if (progress)
        progress("SDIO: helper booted, uploading firmware...\n");
    if (upload_main(ioport, wifi_fw_main_start,
                    (uint32_t)(wifi_fw_main_end - wifi_fw_main_start)))
        return -1;

    start = s5l_timer_ticks();
    for (;;) {
        uint16_t scratch;
        if (read_word(1, SCRATCH_REG, &scratch))
            return -1;
        if (scratch == FW_STATUS_OK)
            break;
        if ((uint32_t)(s5l_timer_ticks() - start) > 500u)
            return -1;
    }

    if (progress)
        progress("SDIO: firmware running.\n");

    return 0;
}
