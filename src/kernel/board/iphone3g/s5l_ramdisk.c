#include "types.h"
#include "s5l_ramdisk.h"

const s5l_ramdisk_header_t* s5l_ramdisk_header(void) {
    return (const s5l_ramdisk_header_t*)S5L_RAMDISK_ADDR;
}

int s5l_ramdisk_header_valid(const s5l_ramdisk_header_t* header) {
    if (header->magic != S5L_RAMDISK_MAGIC)
        return 0;
    if (header->version != S5L_RAMDISK_VERSION)
        return 0;
    if (header->length > S5L_RAMDISK_MAX_LENGTH)
        return 0;
    return 1;
}

const uint8_t* s5l_ramdisk_payload(const s5l_ramdisk_header_t* header) {
    return (const uint8_t*)(header + 1);
}

uint32_t s5l_ramdisk_checksum(const s5l_ramdisk_header_t* header) {
    const uint8_t* data = s5l_ramdisk_payload(header);
    uint32_t sum = 0;

    for (uint32_t i = 0; i < header->length; i++)
        sum += data[i];

    return sum;
}
