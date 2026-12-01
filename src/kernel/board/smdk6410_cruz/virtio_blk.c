#include "types.h"
#include "virtio_blk.h"

extern const uint8_t cruz_root_start[];
extern const uint8_t cruz_root_end[];

static uint32_t sector_count(void) {
    static uint32_t sectors;
    if (!sectors)
        sectors = (uint32_t)(cruz_root_end - cruz_root_start) / 512u;
    return sectors;
}

static uint32_t base_address(void) {
    return (uint32_t)cruz_root_start;
}

int virtio_blk_init(void) {
    return sector_count() ? 1 : 0;
}

int virtio_blk_ready(void) {
    return sector_count() != 0;
}

int virtio_blk_read(uint64_t sector, void* buffer, uint32_t count) {
    uint32_t sectors = sector_count();
    if (!sectors || sector >= sectors || count > sectors - sector)
        return -1;
    const uint8_t* source = (const uint8_t*)(base_address() + (uint32_t)sector * 512u);
    uint8_t* destination = buffer;
    if ((((uint32_t)source | (uint32_t)destination) & 3u) == 0) {
        const uint32_t* words = (const uint32_t*)source;
        uint32_t* out = (uint32_t*)destination;
        for (uint32_t i = 0; i < count * 128u; i++)
            out[i] = words[i];
    } else {
        for (uint32_t i = 0; i < count * 512u; i++)
            destination[i] = source[i];
    }
    return 0;
}

int virtio_blk_write(uint64_t sector, const void* buffer, uint32_t count) {
    uint32_t sectors = sector_count();
    if (!sectors || sector >= sectors || count > sectors - sector)
        return -1;
    uint8_t* destination = (uint8_t*)(base_address() + (uint32_t)sector * 512u);
    const uint8_t* source = buffer;
    if ((((uint32_t)source | (uint32_t)destination) & 3u) == 0) {
        const uint32_t* in = (const uint32_t*)source;
        uint32_t* out = (uint32_t*)destination;
        for (uint32_t i = 0; i < count * 128u; i++)
            out[i] = in[i];
    } else {
        for (uint32_t i = 0; i < count * 512u; i++)
            destination[i] = source[i];
    }
    return 0;
}

uint64_t virtio_blk_sectors(void) {
    return sector_count();
}
