#ifndef BOARD_VIRT_VIRTIO_RNG_H
#define BOARD_VIRT_VIRTIO_RNG_H

#include "types.h"

int virtio_rng_init(void);
int virtio_rng_read(void* buffer, uint32_t length);

#endif
