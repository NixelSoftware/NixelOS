#ifndef BOARD_VIRT_VIRTIO_NET_H
#define BOARD_VIRT_VIRTIO_NET_H

#include "types.h"

int virtio_net_init(void);
uint64_t virtio_net_mac(void);
int virtio_net_receive(uint8_t* out, uint32_t capacity);
int virtio_net_send(const uint8_t* data, uint32_t length);

#endif
