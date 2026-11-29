#include "types.h"
#include "virtio_net.h"

int virtio_net_init(void) {
    return 0;
}

uint64_t virtio_net_mac(void) {
    return 0;
}

int virtio_net_receive(uint8_t* out, uint32_t capacity) {
    (void)out;
    (void)capacity;
    return 0;
}

int virtio_net_send(const uint8_t* data, uint32_t length) {
    (void)data;
    (void)length;
    return 0;
}
