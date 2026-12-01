#include "uart.h"

/* Console is ttySAC1, i.e. UART1, at 0x7F005400. PCLK is 66.5 MHz. */
#define UART1_BASE 0x7F005400u
#define UART_REG(offset) (*(volatile uint32_t*)(UART1_BASE + (offset)))

#define ULCON    0x00u
#define UCON     0x04u
#define UFCON    0x08u
#define UMCON    0x0Cu
#define UTRSTAT  0x10u
#define UTXH     0x20u
#define UBRDIV   0x28u
#define UDIVSLOT 0x2Cu

#define UTRSTAT_TX_EMPTY 0x2u
#define PCLK_HZ          66500000u

void s3c_uart_init(uint32_t baud) {
    if (baud == 0)
        baud = 115200u;
    uint32_t divisor = PCLK_HZ / (baud * 16u);
    if (divisor)
        divisor--;

    UART_REG(ULCON) = 0x3u;    /* 8N1 */
    UART_REG(UCON) = 0x5u;     /* polling, PCLK */
    UART_REG(UFCON) = 0x0u;    /* FIFO off */
    UART_REG(UMCON) = 0x0u;
    UART_REG(UBRDIV) = divisor;
    UART_REG(UDIVSLOT) = 0x1u;
}

void s3c_uart_putc(char c) {
    for (uint32_t spin = 0; spin < 200000u; spin++) {
        if (UART_REG(UTRSTAT) & UTRSTAT_TX_EMPTY)
            break;
    }
    UART_REG(UTXH) = (uint32_t)(uint8_t)c;
}

void s3c_uart_write(const char* text) {
    while (*text)
        s3c_uart_putc(*text++);
}

void s3c_uart_hex(uint32_t value) {
    static const char digits[] = "0123456789abcdef";
    s3c_uart_write("0x");
    for (int shift = 28; shift >= 0; shift -= 4)
        s3c_uart_putc(digits[(value >> shift) & 0xFu]);
}
