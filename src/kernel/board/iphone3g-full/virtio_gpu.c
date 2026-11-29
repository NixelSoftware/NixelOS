#include "types.h"
#include "virtio_gpu.h"

int virtio_gpu_init(uint32_t width, uint32_t height) {
    (void)width;
    (void)height;
    return 0;
}

uint32_t* virtio_gpu_framebuffer(void) {
    return 0;
}

uint32_t virtio_gpu_width(void) {
    return 0;
}

uint32_t virtio_gpu_height(void) {
    return 0;
}

void virtio_gpu_present(void) {
}
