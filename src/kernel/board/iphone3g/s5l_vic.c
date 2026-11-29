#include "types.h"
#include "s5l_vic.h"

#define VIC0_BASE 0x38E00000u

#define VIC_IRQSTATUS     0x000u
#define VIC_RAWINTR       0x008u
#define VIC_INTSELECT     0x00Cu
#define VIC_INTENABLE     0x010u
#define VIC_INTENCLEAR    0x014u
#define VIC_SWPRIORITYMASK 0x024u
#define VIC_VECTADDRS     0x100u
#define VIC_ADDRESS       0xF00u
#define VIC_PERIPHID0     0xFE0u

#define VIC_REG(offset) (*(volatile uint32_t*)(VIC0_BASE + (offset)))

uint32_t s5l_vic_id(void) {
    return (VIC_REG(VIC_PERIPHID0) |
            (VIC_REG(VIC_PERIPHID0 + 4u) << 8) |
            (VIC_REG(VIC_PERIPHID0 + 8u) << 16) |
            (VIC_REG(VIC_PERIPHID0 + 12u) << 24)) & 0xFFFu;
}

int s5l_vic_init(void) {
    uint32_t id = s5l_vic_id();

    /* Mask everything while we reprogram the controller. */
    VIC_REG(VIC_INTENCLEAR) = 0xFFFFFFFFu;
    VIC_REG(VIC_INTSELECT) = 0u;
    VIC_REG(VIC_SWPRIORITYMASK) = 0xFFFFu;

    /* Non-vectored mode: VICADDRESS reads back the source number. */
    for (uint32_t i = 0; i < S5L_VIC_MAX_IRQ; i++)
        VIC_REG(VIC_VECTADDRS + i * 4u) = i;

    return id == 0x192u ? 0 : -1;
}

void s5l_vic_enable(uint32_t irq) {
    if (irq < S5L_VIC_MAX_IRQ)
        VIC_REG(VIC_INTENABLE) |= 1u << irq;
}

void s5l_vic_disable(uint32_t irq) {
    if (irq < S5L_VIC_MAX_IRQ)
        VIC_REG(VIC_INTENCLEAR) = 1u << irq;
}

uint32_t s5l_vic_ack(void) {
    return VIC_REG(VIC_ADDRESS) & 0x3Fu;
}

void s5l_vic_eoi(void) {
    /* PL192: writing VICADDRESS drops the in-service latch. */
    VIC_REG(VIC_ADDRESS) = 1u;
}
