#include "types.h"
#include "uart.h"

__attribute__((noreturn)) void arm_exception(uint32_t vector, uint32_t lr) {
    s5l_uart_write("\nEXCEPTION vector=");
    s5l_uart_putc((char)('0' + vector));
    s5l_uart_write(" lr=");
    s5l_uart_hex(lr);
    s5l_uart_write("\n");
    for (;;)
        __asm__ volatile ("wfi");
}

__attribute__((noreturn)) void arm_main(uint32_t arg) {
    s5l_uart_init(115200);
    s5l_uart_write("\nNixelOS iPhone 3G bring-up\n");
    s5l_uart_write("entry argument: ");
    s5l_uart_hex(arg);
    s5l_uart_write("\n");

    for (;;) {
        for (volatile uint32_t i = 0; i < 2000000u; i++)
            ;
        s5l_uart_putc('.');
    }
}
