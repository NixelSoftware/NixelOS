#ifndef NIXEL_BOARD_GOYAVE_UART_H
#define NIXEL_BOARD_GOYAVE_UART_H

#include "types.h"

void goyave_uart_init(uint32_t baud);
void goyave_uart_putc(char c);
void goyave_uart_write(const char *text);
void goyave_uart_hex(uint32_t value);

#endif
