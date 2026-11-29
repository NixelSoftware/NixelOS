#include "types.h"
#include "virtio_rng.h"
#include "arch/arch.h"

static uint32_t fallback_state;

static uint32_t fallback_next(void) {
    uint32_t x = fallback_state;
    if (!x)
        x = (uint32_t)arch_timer_ticks() ^ (uint32_t)&x;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    fallback_state = x;
    return x;
}

int virtio_rng_init(void) {
    return 0;
}

int virtio_rng_read(void* buffer, uint32_t length) {
    (void)buffer;
    (void)length;
    return -1;
}

int kernel_entropy(void* context, uint8_t* out, unsigned length) {
    (void)context;
    if (!out)
        return -1;
    for (unsigned i = 0; i < length; i++)
        out[i] = (uint8_t)fallback_next();
    return 0;
}
