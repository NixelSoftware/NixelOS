#include "adi.h"

#define ADI_CTL_BASE   0xF53F0000u
#define ADI_CTRL0      (ADI_CTL_BASE + 0x04u)
#define ADI_CHNL_PRI   (ADI_CTL_BASE + 0x08u)
#define ADI_RD_CMD     (ADI_CTL_BASE + 0x24u)
#define ADI_RD_DATA    (ADI_CTL_BASE + 0x28u)
#define ADI_FIFO_STS   (ADI_CTL_BASE + 0x2Cu)
#define ADI_CHNL_EN    (ADI_CTL_BASE + 0x3Cu)
#define ADI_SLAVE_BASE 0xF53F8000u
#define ADI_SLAVE_PHYS 0x40038000u

#define FIFO_EMPTY (1u << 10)
#define RD_BUSY    (1u << 31)

#define AON_APB_EB0 (*(volatile uint32_t *)0xF5250000u)

static int adi_timeout;

void goyave_adi_init(void)
{
    int i;

    AON_APB_EB0 |= (1u << 16);

    *(volatile uint32_t *)ADI_CHNL_PRI = 0;
    *(volatile uint32_t *)ADI_CHNL_EN |= (1u << 2) | (1u << 3);

    for (i = 0; i < 1000; i++) {
        __asm__ volatile("");
    }
}

uint16_t goyave_adi_read(uint32_t phys)
{
    uint32_t value = 0;
    int i;

    adi_timeout = 0;
    *(volatile uint32_t *)ADI_RD_CMD = phys;

    for (i = 0; i < 2000; i++) {
        value = *(volatile uint32_t *)ADI_RD_DATA;
        if ((value & RD_BUSY) == 0) {
            break;
        }
    }
    if (value & RD_BUSY) {
        adi_timeout = 1;
    }
    return (uint16_t)(value & 0xFFFFu);
}

void goyave_adi_write(uint32_t phys, uint16_t value)
{
    volatile uint32_t *reg =
        (volatile uint32_t *)(ADI_SLAVE_BASE + (phys - ADI_SLAVE_PHYS));
    int i;

    *reg = value;

    for (i = 0; i < 1000; i++) {
        if (*(volatile uint32_t *)ADI_FIFO_STS & FIFO_EMPTY) {
            break;
        }
    }
}

void goyave_touch_power_on(void)
{
    uint16_t value;

    value = goyave_adi_read(0x40038814u);
    if (adi_timeout) {
        return;
    }

    value = goyave_adi_read(0x4003882Cu);
    if (adi_timeout) {
        return;
    }
    goyave_adi_write(0x4003882Cu, (uint16_t)(value | 0x00FFu));

    value = goyave_adi_read(0x40038814u);
    if (adi_timeout) {
        return;
    }
    goyave_adi_write(0x40038814u, (uint16_t)(value & ~0x0008u));
}
