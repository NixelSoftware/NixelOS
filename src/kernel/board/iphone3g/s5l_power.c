#include "types.h"
#include "s5l_power.h"

/* Power/hold button: GPIO port 22 bit 5, active high. */
#define GPIO_BASE 0x3E400000u
#define GPIO_PORT_STRIDE 0x20u
#define GPIO_DAT 0x04u
#define POWER_BUTTON_PORT 22u
#define POWER_BUTTON_BIT 5u

#define DEBOUNCE_TICKS 5u

static uint32_t held_ticks;
static uint32_t baseline;

static inline uint32_t power_button_level(void) {
    volatile uint32_t* dat = (volatile uint32_t*)(GPIO_BASE +
        POWER_BUTTON_PORT * GPIO_PORT_STRIDE + GPIO_DAT);
    return (*dat >> POWER_BUTTON_BIT) & 1u;
}

void s5l_power_init(void) {
    held_ticks = 0;
    /* Edge-relative to the boot state so the shortcut works regardless of
     * whether this board's hold line is active high or low. */
    baseline = power_button_level();
}

void s5l_power_poll(void) {
    if (power_button_level() != baseline) {
        if (held_ticks < DEBOUNCE_TICKS)
            held_ticks++;
        if (held_ticks >= DEBOUNCE_TICKS)
            s5l_power_reboot();
    } else {
        held_ticks = 0;
    }
}

/* OpenIBoot is resident at its physical load address 0x08000000. Jump there
 * rather than to its virtual 0x0 alias: with the MMU off, 0x0 is not RAM, but
 * 0x08000000 runs OpenIBoot's MIU-remap/relocation path exactly like the boot
 * ROM. A hard reset makes OpenIBoot think the FTL was shut down uncleanly and
 * triggers a multi-minute NAND restore. */
#define OPENIBOOT_ENTRY 0x08000000u

__attribute__((noreturn)) void s5l_power_reboot(void) {
    uint32_t zero = 0;
    uint32_t sctlr;

    __asm__ volatile ("cpsid if" : : : "memory");

    /* Clean/invalidate the data cache, then the I-cache and TLB. */
    __asm__ volatile ("mcr p15, 0, %0, c7, c14, 0" : : "r"(zero) : "memory");
    __asm__ volatile ("mcr p15, 0, %0, c7, c5, 0" : : "r"(zero) : "memory");
    __asm__ volatile ("mcr p15, 0, %0, c8, c7, 0" : : "r"(zero) : "memory");
    __asm__ volatile ("mcr p15, 0, %0, c7, c10, 4" : : "r"(zero) : "memory");
    __asm__ volatile ("mcr p15, 0, %0, c7, c5, 4" : : "r"(zero) : "memory");

    /* Run OpenIBoot with the MMU and caches off, as it expects at its reset
     * vector; platform_init() will re-enable them. */
    __asm__ volatile ("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    sctlr &= ~((1u << 0) | (1u << 2) | (1u << 12));
    __asm__ volatile ("mcr p15, 0, %0, c1, c0, 0" : : "r"(sctlr) : "memory");
    __asm__ volatile ("mcr p15, 0, %0, c7, c5, 4" : : "r"(zero) : "memory");

    ((void (*)(void))OPENIBOOT_ENTRY)();

    for (;;)
        __asm__ volatile ("nop");
}
