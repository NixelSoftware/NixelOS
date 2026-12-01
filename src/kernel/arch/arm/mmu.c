#include "types.h"
#include "mmu.h"
#include "mm.h"
#include "arch/arch.h"

#define L1_ENTRIES    4096u
#define SECTION_SIZE  0x00100000u
#ifdef BOARD_IPHONE3G
#define RAM_BASE      0x08000000u
#define RAM_SIZE      0x08000000u
#define SEC_NORMAL    0x0C0Eu
#elif defined(BOARD_SMDK6410_CRUZ_FULL)
#define RAM_BASE      0x50000000u
#define RAM_SIZE      0x10000000u
#define SEC_NORMAL    0x0C0Eu
#else
#define RAM_BASE      0x40000000u
#define RAM_SIZE      0x10000000u
#define SEC_NORMAL    0x1C0Eu
#endif
#define SEC_DEVICE    0xC16u

static uint32_t l1_table[L1_ENTRIES] __attribute__((aligned(16384)));
static uint32_t active_root;

static inline void write_ttbr0(uint32_t value) {
    __asm__ volatile ("mcr p15, 0, %0, c2, c0, 0" : : "r"(value) : "memory");
}

static inline void write_ttbcr(uint32_t value) {
    __asm__ volatile ("mcr p15, 0, %0, c2, c0, 2" : : "r"(value) : "memory");
}

static inline void write_dacr(uint32_t value) {
    __asm__ volatile ("mcr p15, 0, %0, c3, c0, 0" : : "r"(value) : "memory");
}

static inline uint32_t read_sctlr(void) {
    uint32_t value;
    __asm__ volatile ("mrc p15, 0, %0, c1, c0, 0" : "=r"(value));
    return value;
}

static inline void write_sctlr(uint32_t value) {
    __asm__ volatile ("mcr p15, 0, %0, c1, c0, 0" : : "r"(value) : "memory");
}

static void map_section(uint32_t address, uint32_t attributes) {
    l1_table[address >> 20] = (address & 0xFFF00000u) | attributes;
}

static void map_range(uint32_t base, uint32_t size, uint32_t attributes) {
    for (uint32_t address = base; address < base + size; address += SECTION_SIZE)
        map_section(address, attributes);
}

void arm_mmu_init(void) {
    for (uint32_t i = 0; i < L1_ENTRIES; i++)
        l1_table[i] = 0;

#ifdef BOARD_IPHONE3G
    map_range(0x38000000u, 0x08000000u, SEC_DEVICE);
    map_range(0x08000000u, 0x07D00000u, SEC_NORMAL);
    map_range(0x0FD00000u, 0x00300000u, SEC_DEVICE);
#elif defined(BOARD_SMDK6410_CRUZ_FULL)
    map_range(RAM_BASE, RAM_SIZE, SEC_NORMAL);
    map_range(0x70000000u, 0x10000000u, SEC_DEVICE);
#else
    map_range(0x08000000u, 0x00200000u, SEC_DEVICE);
    map_range(0x09000000u, 0x00100000u, SEC_DEVICE);
    map_range(0x0A000000u, 0x00100000u, SEC_DEVICE);
    map_range(0x3EF00000u, 0x00100000u, SEC_DEVICE); /* PCI I/O ports */
    map_range(0x3F000000u, 0x00100000u, SEC_DEVICE); /* PCI config, bus 0 */
    map_range(RAM_BASE, RAM_SIZE, SEC_NORMAL);
#endif

    write_ttbcr(0);
    write_ttbr0((uint32_t)l1_table);
    write_dacr(0x55555555u);

    arch_dsb();
    arch_isb();

    uint32_t sctlr = read_sctlr();
    sctlr &= ~(1u << 1);
    sctlr |= (1u << 0) | (1u << 2) | (1u << 12) | (1u << 22);
    write_sctlr(sctlr);

    active_root = (uint32_t)l1_table;

    arch_dsb();
    arch_isb();
}

uint32_t arch_current_address_space(void) {
    return active_root;
}

uint32_t arch_kernel_address_space(void) {
    return (uint32_t)l1_table;
}

void arch_flush_tlb(void) {
    uint32_t zero = 0;
    __asm__ volatile ("mcr p15, 0, %0, c8, c7, 0" : : "r"(zero) : "memory");
    arch_dsb();
    arch_isb();
}

void arch_switch_address_space(uint32_t root_phys) {
    if (!root_phys) root_phys = (uint32_t)l1_table;
    if (root_phys == active_root) return;
    active_root = root_phys;
    write_ttbr0(root_phys);
    arch_flush_tlb();
}

uint32_t arm_mmu_sctlr(void) {
    return read_sctlr();
}

#define ARM_SPACE_SLOTS 8u
#define APP_L1_FIRST    (APP_VIRTUAL_BASE >> 20)
#define APP_L1_COUNT    4u
#define HEAP_L1_FIRST   (0x20000000u >> 20)
#define HEAP_L1_COUNT   16u
#define HEAP_BASE       0x20000000u
#define HEAP_LIMIT      0x21000000u
#define PAGE_RW         0x03Eu
#define PAGE_RW_XN      0x03Fu
#define PAGE_RO         0x23Eu

struct heap_record {
    uint32_t address;
    uint32_t pages;
};

struct arch_address_space {
    uint32_t* l1;
    uint32_t heap_next;
    struct heap_record heap[16];
    uint8_t used;
};

static struct arch_address_space address_spaces[ARM_SPACE_SLOTS];
static uint32_t space_l1[ARM_SPACE_SLOTS][L1_ENTRIES] __attribute__((aligned(16384)));
static uint32_t space_l2[ARM_SPACE_SLOTS][APP_L1_COUNT + HEAP_L1_COUNT][256]
    __attribute__((aligned(1024)));

static uint32_t* l2_for(struct arch_address_space* space, uint32_t virt) {
    uint32_t entry = space->l1[virt >> 20];
    if ((entry & 3u) != 1u) return 0;
    return (uint32_t*)(entry & 0xFFFFFC00u);
}

static int map_page(struct arch_address_space* space, uint32_t virt,
                    uint32_t attributes, uint32_t* phys_out) {
    uint32_t* l2 = l2_for(space, virt);
    if (!l2) return -1;
    uint32_t* entry = &l2[(virt >> 12) & 0xFFu];
    if ((*entry & 3u) == 2u) return -1;
    uint32_t frame = paging_frame_alloc();
    if (!frame) return -1;
    *entry = (frame & 0xFFFFF000u) | attributes;
    if (phys_out) *phys_out = frame;
    return 0;
}

static void unmap_pages(struct arch_address_space* space, uint32_t virt,
                        uint32_t pages) {
    for (uint32_t i = 0; i < pages; i++) {
        uint32_t address = virt + i * PAGE_SIZE;
        uint32_t* l2 = l2_for(space, address);
        if (!l2) continue;
        uint32_t* entry = &l2[(address >> 12) & 0xFFu];
        if ((*entry & 3u) == 2u) {
            paging_frame_free(*entry & 0xFFFFF000u);
            *entry = 0;
        }
    }
}

static struct arch_address_space* active_space(void) {
    for (uint32_t i = 0; i < ARM_SPACE_SLOTS; i++)
        if (address_spaces[i].used && (uint32_t)address_spaces[i].l1 == active_root)
            return &address_spaces[i];
    return 0;
}

arch_address_space_t* arch_address_space_create(void) {
    for (uint32_t slot = 0; slot < ARM_SPACE_SLOTS; slot++) {
        if (address_spaces[slot].used) continue;
        struct arch_address_space* space = &address_spaces[slot];
        space->used = 1;
        space->l1 = space_l1[slot];
        for (uint32_t entry = 0; entry < L1_ENTRIES; entry++) {
            uint32_t value = l1_table[entry];
            if ((value & 3u) == 2u) value &= ~0x800u;
            space->l1[entry] = value;
        }
        for (uint32_t i = 0; i < APP_L1_COUNT; i++) {
            uint32_t* table = space_l2[slot][i];
            for (uint32_t entry = 0; entry < 256u; entry++) table[entry] = 0;
            space->l1[APP_L1_FIRST + i] = (uint32_t)table | 1u;
        }
        for (uint32_t i = 0; i < HEAP_L1_COUNT; i++) {
            uint32_t* table = space_l2[slot][APP_L1_COUNT + i];
            for (uint32_t entry = 0; entry < 256u; entry++) table[entry] = 0;
            space->l1[HEAP_L1_FIRST + i] = (uint32_t)table | 1u;
        }
        space->heap_next = HEAP_BASE;
        for (uint32_t i = 0; i < 16u; i++) {
            space->heap[i].address = 0;
            space->heap[i].pages = 0;
        }
        return (arch_address_space_t*)space;
    }
    return 0;
}

void arch_address_space_destroy(arch_address_space_t* space) {
    if (!space) return;
    struct arch_address_space* slot = (struct arch_address_space*)space;
    unmap_pages(slot, APP_VIRTUAL_BASE, APP_L1_COUNT * 256u);
    unmap_pages(slot, HEAP_BASE, HEAP_L1_COUNT * 256u);
    if (active_root == (uint32_t)slot->l1) arch_flush_tlb();
    slot->used = 0;
}

int arch_address_space_map(arch_address_space_t* space, uint32_t virt,
                           uint8_t writable, uint32_t* phys_out) {
    if (!space) return -1;
    if (virt < APP_VIRTUAL_BASE || virt >= APP_VIRTUAL_BASE + APP_L1_COUNT * SECTION_SIZE)
        return -1;
    struct arch_address_space* slot = (struct arch_address_space*)space;
    if (map_page(slot, virt, writable ? PAGE_RW : PAGE_RO, phys_out) != 0)
        return -1;
    if (active_root == (uint32_t)slot->l1) arch_flush_tlb();
    return 0;
}

uint32_t arch_address_space_root(const arch_address_space_t* space) {
    if (!space) return 0;
    return (uint32_t)((const struct arch_address_space*)space)->l1;
}

int arch_address_space_protect(arch_address_space_t* space, uint32_t virt,
                               uint32_t length, int writable, int executable) {
    if (!space || !length) return -1;
    struct arch_address_space* slot = (struct arch_address_space*)space;
    uint32_t end = virt + length;
    for (uint32_t address = virt & ~(PAGE_SIZE - 1u); address < end; address += PAGE_SIZE) {
        uint32_t* l2 = l2_for(slot, address);
        if (!l2) return -1;
        uint32_t* entry = &l2[(address >> 12) & 0xFFu];
        if ((*entry & 3u) != 2u && (*entry & 3u) != 3u) return -1;
        if (writable) {
            *entry |= 0x30u;
            *entry &= ~0x200u;
        } else {
            *entry |= 0x20u;
            *entry &= ~0x10u;
        }
        if (executable) *entry &= ~1u;
        else *entry |= 1u;
    }
    if (active_root == (uint32_t)slot->l1) arch_flush_tlb();
    return 0;
}

uint32_t arm_user_heap_alloc(uint32_t bytes) {
    if (!bytes) return 0;
    struct arch_address_space* space = active_space();
    if (!space) return 0;
    uint32_t size = (bytes + PAGE_SIZE - 1u) & ~(PAGE_SIZE - 1u);
    uint32_t virt = space->heap_next;
    if (virt < HEAP_BASE || virt + size > HEAP_LIMIT) return 0;
    for (uint32_t offset = 0; offset < size; offset += PAGE_SIZE) {
        if (map_page(space, virt + offset, PAGE_RW_XN, 0) != 0) {
            unmap_pages(space, virt, offset / PAGE_SIZE);
            return 0;
        }
    }
    space->heap_next = virt + size;
    for (uint32_t i = 0; i < 16u; i++) {
        if (space->heap[i].address) continue;
        space->heap[i].address = virt;
        space->heap[i].pages = size / PAGE_SIZE;
        break;
    }
    arch_flush_tlb();
    return virt;
}

int arm_user_heap_free(uint32_t address) {
    if (address < HEAP_BASE || address >= HEAP_LIMIT) return -1;
    struct arch_address_space* space = active_space();
    if (!space) return -1;
    for (uint32_t i = 0; i < 16u; i++) {
        if (space->heap[i].address != address) continue;
        unmap_pages(space, address, space->heap[i].pages);
        space->heap[i].address = 0;
        space->heap[i].pages = 0;
        arch_flush_tlb();
        return 0;
    }
    return -1;
}

int arch_user_range_valid(uint32_t address, uint32_t length, int writable) {
    if (!length) return 0;
    uint32_t end = address + length - 1u;
    for (uint32_t page = address & ~(PAGE_SIZE - 1u);; page += PAGE_SIZE) {
        uint32_t entry = ((uint32_t*)active_root)[page >> 20];
        if ((entry & 3u) == 2u) {
            uint32_t access = (entry >> 10) & 3u;
            if (access == 0u || access == 2u) return 0;
            if (writable && access != 3u) return 0;
        } else if ((entry & 3u) == 1u) {
            uint32_t* l2 = (uint32_t*)(entry & 0xFFFFFC00u);
            entry = l2[(page >> 12) & 0xFFu];
            uint32_t type = entry & 3u;
            if (type != 2u && type != 3u) return 0;
            uint32_t ap0 = (entry >> 4) & 1u;
            uint32_t ap1 = (entry >> 5) & 1u;
            uint32_t apx = (entry >> 9) & 1u;
            if (!ap1) return 0;
            if (writable && (apx || !ap0)) return 0;
        } else {
            return 0;
        }
        if (page >= (end & ~(PAGE_SIZE - 1u))) break;
    }
    return 1;
}