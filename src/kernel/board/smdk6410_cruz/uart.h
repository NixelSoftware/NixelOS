#ifndef BOARD_SMDK6410_UART_H
#define BOARD_SMDK6410_UART_H

#include "types.h"

void s3c_uart_init(uint32_t baud);
void s3c_uart_putc(char c);
void s3c_uart_write(const char* text);
void s3c_uart_hex(uint32_t value);

#endif
