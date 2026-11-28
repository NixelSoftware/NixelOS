#ifndef BOARD_VIRT_VIRT_PCI_H
#define BOARD_VIRT_VIRT_PCI_H

#include "types.h"

/* QEMU virt PCIe windows with -M virt,highmem=off. */
#define VIRT_PCI_PIO_BASE  0x3EFF0000u
#define VIRT_PCI_ECAM_BASE 0x3F000000u

/* Find a function-0 device on bus 0, place its I/O BAR0 at `port`, and enable
 * I/O decode and bus mastering with INTx off. There is no firmware to do this
 * under -kernel boot. Returns the CPU address of the BAR, or 0 if absent. */
uint32_t virt_pci_enable_io(uint16_t vendor, uint16_t device, uint16_t port);

#endif
