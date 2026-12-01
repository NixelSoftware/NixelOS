#include "serial.h"
#include "uart.h"

void s3c_serial_init(void) {
    s3c_uart_init(115200);
}

void s3c_serial_putc(char c) {
    s3c_uart_putc(c);
}

void s3c_serial_write(const char* text) {
    s3c_uart_write(text);
}
