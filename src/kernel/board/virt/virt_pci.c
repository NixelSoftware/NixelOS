#include "virt_pci.h"

#define CFG_ID      0x00u
#define CFG_COMMAND 0x04u
#define CFG_BAR0    0x10u

#define COMMAND_IO       0x0001u
#define COMMAND_MASTER   0x0004u
#define COMMAND_INTX_OFF 0x0400u

static volatile uint32_t* config(uint32_t slot, uint32_t reg) {
    return (volatile uint32_t*)(VIRT_PCI_ECAM_BASE + (slot << 15) + reg);
}

uint32_t virt_pci_enable_io(uint16_t vendor, uint16_t device, uint16_t port) {
    uint32_t id = (uint32_t)vendor | ((uint32_t)device << 16);
    for (uint32_t slot = 0; slot < 32u; slot++) {
        if (*config(slot, CFG_ID) != id) continue;
        *config(slot, CFG_BAR0) = port;
        if (!(*config(slot, CFG_BAR0) & 1u)) return 0; /* not an I/O BAR */
        /* The upper half is write-one-to-clear status; write it as zero. */
        *config(slot, CFG_COMMAND) = (*config(slot, CFG_COMMAND) & 0xFFFFu) |
                                     COMMAND_IO | COMMAND_MASTER | COMMAND_INTX_OFF;
        __asm__ volatile ("dsb" : : : "memory");
        return VIRT_PCI_PIO_BASE + port;
    }
    return 0;
}
