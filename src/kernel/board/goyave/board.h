#ifndef NIXEL_BOARD_GOYAVE_BOARD_H
#define NIXEL_BOARD_GOYAVE_BOARD_H

#include "types.h"

#define GOYAVE_DISPC_BASE      0xF5122000u
#define GOYAVE_FB_FALLBACK     0x9EEF4000u
#define GOYAVE_UART_BASE       0xF5362000u
#define GOYAVE_UART_CLK        26000000u
#define GOYAVE_PANEL_WIDTH     1024u
#define GOYAVE_PANEL_HEIGHT    600u

static inline int goyave_addr_in_ram(uint32_t addr)
{
    return (addr - 0x80000000u) <= 0x3FFFFFFFu;
}

#endif
