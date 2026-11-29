#ifndef BOARD_IPHONE3G_UART_H
#define BOARD_IPHONE3G_UART_H

#include "types.h"

void s5l_uart_init(uint32_t baud);
void s5l_uart_putc(char c);
void s5l_uart_write(const char* text);
void s5l_uart_hex(uint32_t value);

#endif
