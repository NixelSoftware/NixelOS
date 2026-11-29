#ifndef BOARD_IPHONE3G_S5L_RAMDISK_H
#define BOARD_IPHONE3G_S5L_RAMDISK_H

#include "types.h"

/* Loaded by oibc above the kernel, well below OpenIBoot's 0x0A000000 heap. */
#define S5L_RAMDISK_ADDR 0x09200000u
#define S5L_RAMDISK_MAGIC 0x4D41524Eu /* "NRAM" */
#define S5L_RAMDISK_VERSION 1u
#define S5L_RAMDISK_MAX_LENGTH (8u * 1024u * 1024u)

#define S5L_RAMDISK_TYPE_TEXT   1u
#define S5L_RAMDISK_TYPE_RGB565 2u

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t type;
    uint32_t width;
    uint32_t height;
    uint32_t length;
    uint32_t checksum;
    uint32_t reserved;
    char name[32];
} s5l_ramdisk_header_t;

typedef char s5l_ramdisk_header_must_be_64_bytes[
    sizeof(s5l_ramdisk_header_t) == 64u ? 1 : -1];

const s5l_ramdisk_header_t* s5l_ramdisk_header(void);
int      s5l_ramdisk_header_valid(const s5l_ramdisk_header_t* header);
uint32_t s5l_ramdisk_checksum(const s5l_ramdisk_header_t* header);
const uint8_t* s5l_ramdisk_payload(const s5l_ramdisk_header_t* header);

#endif
