#include "serial.h"
#include "uart.h"

void virt_serial_init(void) {
    s5l_uart_init(115200);
}

void virt_serial_putc(char c) {
    s5l_uart_putc(c);
}

void virt_serial_write(const char* text) {
    s5l_uart_write(text);
}
