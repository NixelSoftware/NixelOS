#include "types.h"
#include "virtio_blk.h"

#define RAMDISK_BASE   0x0E000000u
#define RAMDISK_SECTORS 16384u

int virtio_blk_init(void) {
    return 1;
}

int virtio_blk_ready(void) {
    return 1;
}

int virtio_blk_read(uint64_t sector, void* buffer, uint32_t count) {
    if (sector >= RAMDISK_SECTORS || count > RAMDISK_SECTORS - sector)
        return -1;
    const uint8_t* source = (const uint8_t*)(RAMDISK_BASE + (uint32_t)sector * 512u);
    uint8_t* destination = buffer;
    if (((uint32_t)source | (uint32_t)destination) & 3u) {
        for (uint32_t i = 0; i < count * 512u; i++)
            destination[i] = source[i];
    } else {
        const uint32_t* words = (const uint32_t*)source;
        uint32_t* out = (uint32_t*)destination;
        for (uint32_t i = 0; i < count * 128u; i++)
            out[i] = words[i];
    }
    return 0;
}

int virtio_blk_write(uint64_t sector, const void* buffer, uint32_t count) {
    if (sector >= RAMDISK_SECTORS || count > RAMDISK_SECTORS - sector)
        return -1;
    volatile uint8_t* destination = (volatile uint8_t*)(RAMDISK_BASE + (uint32_t)sector * 512u);
    const uint8_t* source = buffer;
    if (((uint32_t)destination | (uint32_t)source) & 3u) {
        for (uint32_t i = 0; i < count * 512u; i++)
            destination[i] = source[i];
    } else {
        volatile uint32_t* words = (volatile uint32_t*)destination;
        const uint32_t* in = (const uint32_t*)source;
        for (uint32_t i = 0; i < count * 128u; i++)
            words[i] = in[i];
    }
    return 0;
}

uint64_t virtio_blk_sectors(void) {
    return RAMDISK_SECTORS;
}
