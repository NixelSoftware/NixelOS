#include "types.h"
#include "virt_pci.h"
#include "hal/audio.h"

const audio_driver_ops_t es1370_ops = { .name = "none" };

int32_t es1370_probe(void) {
    return -1;
}

uint32_t virt_pci_enable_io(uint16_t vendor, uint16_t device, uint16_t port) {
    (void)vendor;
    (void)device;
    (void)port;
    return 0;
}
