#include "types.h"
#include "s5l_power.h"

#define GPIO_BASE        0x3E400000u
#define GPIO_PORT_STRIDE 0x20u
#define GPIO_DAT         0x04u
#define POWER_BUTTON_PORT 22u
#define POWER_BUTTON_BIT  5u

#define DEBOUNCE_TICKS 5u

#define WDT_CTRL   0x3E300000u
#define WDT_ENABLE 0x100000u

static uint32_t held_ticks;
static uint32_t baseline;

static inline uint32_t power_button_level(void) {
    volatile uint32_t* dat = (volatile uint32_t*)(GPIO_BASE +
        POWER_BUTTON_PORT * GPIO_PORT_STRIDE + GPIO_DAT);
    return (*dat >> POWER_BUTTON_BIT) & 1u;
}

void s5l_power_init(void) {
    held_ticks = 0;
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

int s5l_home_button_pressed(void) {
    volatile uint32_t* dat = (volatile uint32_t*)(GPIO_BASE +
        POWER_BUTTON_PORT * GPIO_PORT_STRIDE + GPIO_DAT);
    static int home_baseline = -1;
    int level = (*dat >> 0) & 1;

    if (home_baseline < 0) {
        home_baseline = level;
        return 0;
    }
    return level != home_baseline;
}

int s5l_volume_up_pressed(void) {
    volatile uint32_t* dat = (volatile uint32_t*)(GPIO_BASE +
        POWER_BUTTON_PORT * GPIO_PORT_STRIDE + GPIO_DAT);
    static int volume_baseline = -1;
    int level = (*dat >> 1) & 1;

    if (volume_baseline < 0) {
        volume_baseline = level;
        return 0;
    }
    return level != volume_baseline;
}

__attribute__((noreturn)) void s5l_power_reboot(void) {
    __asm__ volatile ("cpsid if" : : : "memory");
    *(volatile uint32_t*)WDT_CTRL = WDT_ENABLE;

    for (;;)
        __asm__ volatile ("nop");
}
