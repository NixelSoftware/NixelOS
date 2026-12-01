#include "uart.h"
#include "board.h"

#define UART_REG(offset) (*(volatile uint32_t *)(GOYAVE_UART_BASE + (offset)))

static void uart_wait_tx(void)
{
    uint32_t spins = 0x3D40u;

    while (spins != 0) {
        if ((UART_REG(0x0C) & 0xFF00u) == 0) {
            break;
        }
        spins--;
    }
}

void goyave_uart_putc(char c)
{
    uart_wait_tx();
    UART_REG(0x00) = (uint8_t)c;
}

void goyave_uart_write(const char *text)
{
    while (*text != '\0') {
        goyave_uart_putc(*text++);
    }
}

void goyave_uart_hex(uint32_t value)
{
    static const char digits[] = "0123456789ABCDEF";
    int shift;

    goyave_uart_putc('0');
    goyave_uart_putc('x');
    for (shift = 28; shift >= 0; shift -= 4) {
        goyave_uart_putc(digits[(value >> shift) & 0xFu]);
    }
}

void goyave_uart_init(uint32_t baud)
{
    uint32_t prescaler;
    uint32_t divisor;

    if (baud == 0) {
        prescaler = 0;
        divisor = 225;
    } else if (baud > GOYAVE_UART_CLK) {
        prescaler = 0;
        divisor = 1;
    } else {
        uint32_t value = GOYAVE_UART_CLK / baud;
        prescaler = (value >> 16) & 0x1Fu;
        divisor = value & 0xFFFFu;
    }

    UART_REG(0x10) = 0;
    UART_REG(0x14) = 0xFFFFFFFFu;
    UART_REG(0x18) = 28;
    UART_REG(0x1C) = 0;
    UART_REG(0x24) = divisor;
    UART_REG(0x28) = prescaler;
    UART_REG(0x20) = 0x4060u;
    UART_REG(0x14) = 0xFFFFFFFFu;
}
