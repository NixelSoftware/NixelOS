#include "uart.h"

#define UART0_BASE 0x3CC00000u
#define UART_REG(offset) (*(volatile uint32_t*)(UART0_BASE + (offset)))

#define ULCON   0x00u
#define UCON    0x04u
#define UFCON   0x08u
#define UMCON   0x0Cu
#define UTRSTAT 0x10u
#define UTXH    0x20u

#define UBAUD   0x28u
#define UDIVSLOT 0x2Cu

#define UCON_POLL_EXTCLK 0x405u
#define UTRSTAT_TX_EMPTY 0x4u

#define CLOCK_UART_GATE_REG 0x3C50004Cu
#define CLOCK_UART_GATE_BIT 9u

#define UART_CLOCK 24000000u

void s5l_uart_init(uint32_t baud) {
    uint32_t divisor = UART_CLOCK / (16u * baud);
    if (divisor) divisor--;

    *(volatile uint32_t*)CLOCK_UART_GATE_REG &= ~(1u << CLOCK_UART_GATE_BIT);

    UART_REG(ULCON) = 0x3u;
    UART_REG(UCON) = UCON_POLL_EXTCLK;
    UART_REG(UFCON) = 0x6u;
    UART_REG(UMCON) = 0x0u;
    UART_REG(UBAUD) = divisor;
    UART_REG(UDIVSLOT) = 0x0u;
    UART_REG(UFCON) = 0x1u;
}

void s5l_uart_putc(char c) {
    while ((UART_REG(UTRSTAT) & UTRSTAT_TX_EMPTY) == 0)
        ;
    UART_REG(UTXH) = (uint32_t)(uint8_t)c;
}

void s5l_uart_write(const char* text) {
    while (*text)
        s5l_uart_putc(*text++);
}

void s5l_uart_hex(uint32_t value) {
    static const char digits[] = "0123456789abcdef";
    s5l_uart_write("0x");
    for (int shift = 28; shift >= 0; shift -= 4)
        s5l_uart_putc(digits[(value >> shift) & 0xFu]);
}
