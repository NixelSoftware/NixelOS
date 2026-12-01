#ifndef BOARD_IPHONE3G_S5L_SDIO_H
#define BOARD_IPHONE3G_S5L_SDIO_H

#include "types.h"

typedef struct {
    int present;
    uint8_t cccr;
    uint8_t caps;
    uint32_t ioport;
    uint16_t scratch;
    uint16_t firmware;
} s5l_sdio_info_t;

int s5l_sdio_probe(s5l_sdio_info_t* info);
int s5l_sdio_firmware_ready(const s5l_sdio_info_t* info);
const char* s5l_sdio_probe_text(void);
int s5l_sdio_upload_firmware(void (*progress)(const char* text));

#endif
