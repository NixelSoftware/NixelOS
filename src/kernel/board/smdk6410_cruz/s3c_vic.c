#include "types.h"
#include "s3c_vic.h"

/* S3C6410 has two PL192 VIC blocks. */
#define VIC0_BASE 0x71200000u
#define VIC1_BASE 0x71300000u

#define VIC_IRQSTATUS      0x000u
#define VIC_RAWINTR        0x008u
#define VIC_INTSELECT      0x00Cu
#define VIC_INTENABLE      0x010u
#define VIC_INTENCLEAR     0x014u
#define VIC_SWPRIORITYMASK 0x024u
#define VIC_VECTADDRS      0x100u
#define VIC_ADDRESS        0xF00u
#define VIC_PERIPHID0      0xFE0u

#define VIC0_REG(offset) (*(volatile uint32_t*)(VIC0_BASE + (offset)))
#define VIC1_REG(offset) (*(volatile uint32_t*)(VIC1_BASE + (offset)))

static void vic_init_block(uint32_t base, uint32_t first_irq) {
    volatile uint32_t* vic = (volatile uint32_t*)base;

    vic[VIC_INTENCLEAR / 4u] = 0xFFFFFFFFu;
    vic[VIC_INTSELECT / 4u] = 0u;
    vic[VIC_SWPRIORITYMASK / 4u] = 0xFFFFu;

    for (uint32_t i = 0; i < 32u; i++)
        vic[(VIC_VECTADDRS + i * 4u) / 4u] = first_irq + i;
}

int s3c_vic_init(void) {
    vic_init_block(VIC0_BASE, 0u);
    vic_init_block(VIC1_BASE, 32u);
    return 0;
}

void s3c_vic_enable(uint32_t irq) {
    if (irq < 32u)
        VIC0_REG(VIC_INTENABLE) |= 1u << irq;
    else if (irq < S3C_VIC_MAX_IRQ)
        VIC1_REG(VIC_INTENABLE) |= 1u << (irq - 32u);
}

void s3c_vic_disable(uint32_t irq) {
    if (irq < 32u)
        VIC0_REG(VIC_INTENCLEAR) = 1u << irq;
    else if (irq < S3C_VIC_MAX_IRQ)
        VIC1_REG(VIC_INTENCLEAR) = 1u << (irq - 32u);
}

uint32_t s3c_vic_ack(void) {
    if (VIC0_REG(VIC_IRQSTATUS))
        return VIC0_REG(VIC_ADDRESS) & 0x3Fu;
    if (VIC1_REG(VIC_IRQSTATUS))
        return VIC1_REG(VIC_ADDRESS) & 0x3Fu;
    return 0xFFFFFFFFu;
}

void s3c_vic_eoi(uint32_t irq) {
    if (irq < 32u)
        VIC0_REG(VIC_ADDRESS) = 1u;
    else if (irq < S3C_VIC_MAX_IRQ)
        VIC1_REG(VIC_ADDRESS) = 1u;
}
