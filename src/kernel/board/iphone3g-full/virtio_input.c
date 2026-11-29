#include "types.h"
#include "virtio_input.h"

int virtio_input_init(void) {
    return 0;
}

uint32_t virtio_input_device_count(void) {
    return 0;
}

int virtio_input_poll(char* buffer, uint32_t capacity) {
    (void)buffer;
    (void)capacity;
    return 0;
}

int virtio_input_poll_raw(uint32_t device, virtio_input_event_t* events,
                          uint32_t capacity) {
    (void)device;
    (void)events;
    (void)capacity;
    return 0;
}
