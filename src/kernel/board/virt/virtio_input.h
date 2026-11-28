#ifndef BOARD_VIRT_VIRTIO_INPUT_H
#define BOARD_VIRT_VIRTIO_INPUT_H

#include "types.h"

typedef struct {
    uint16_t type;
    uint16_t code;
    uint16_t value;
} virtio_input_event_t;

int virtio_input_init(void);
uint32_t virtio_input_device_count(void);
int virtio_input_poll(char* buffer, uint32_t capacity);
int virtio_input_poll_raw(uint32_t device, virtio_input_event_t* events,
                          uint32_t capacity);

#endif
