#include "types.h"
#include "s5l_timer.h"
#include "arch/arch.h"

#define TIMER_BASE 0x3E200000u

/* Timer 4 is the 32-bit channel OpenIBoot and XNU use as the tick source. */
#define TIMER4_BASE 0xA0u

#define TIMER_CONFIG      0x00u
#define TIMER_STATE       0x04u
#define TIMER_COUNTBUF    0x08u
#define TIMER_COUNTBUF2   0x0Cu
#define TIMER_PRESCALER   0x10u

#define TIMER_IRQACK      0xF4u
#define TIMER_IRQLATCH    0xF8u
#define TIMER_IRQSTATUS   0x10000u

#define TIMER_STATE_START  1u
#define TIMER_STATE_UPDATE 2u

/* Config 0x1450: PWM/match0 mode, 24 MHz source, /1 divider, match0 IRQ. */
#define TIMER4_CFG_PWM          (1u << 4)
#define TIMER4_CFG_CLK_24M      (1u << 6)
#define TIMER4_CFG_DIV_1        (4u << 8)
#define TIMER4_CFG_INT0_EN      (1u << 12)
#define TIMER4_CFG_VALUE        (TIMER4_CFG_PWM | TIMER4_CFG_CLK_24M | \
                                 TIMER4_CFG_DIV_1 | TIMER4_CFG_INT0_EN)

#define TIMER4_IRQ_BITS 0x00030000u

#define CLOCK_GATE_REG 0x3C50004Cu
#define TIMER_GATE_BIT 5u

#define TIMER4(offset) (*(volatile uint32_t*)(TIMER_BASE + TIMER4_BASE + (offset)))
#define TIMER(offset)  (*(volatile uint32_t*)(TIMER_BASE + (offset)))

static uint32_t interval = S5L_TIMER_FREQUENCY / S5L_TIMER_HZ;
static uint32_t rate_hz = S5L_TIMER_HZ;
static uint32_t ns_per_tick = 1000000000u / S5L_TIMER_HZ;
static volatile uint32_t ticks;

static void timer_set_interval(uint32_t hz) {
    if (hz == 0)
        hz = 1;
    rate_hz = hz;
    ns_per_tick = 1000000000u / hz;
    interval = S5L_TIMER_FREQUENCY / hz;
    if (interval == 0)
        interval = 1;
}

void s5l_timer_init(uint32_t hz) {
    timer_set_interval(hz);

    /* Open the timer clock gate (CLK3 bit 5) and stop the channel. */
    *(volatile uint32_t*)CLOCK_GATE_REG &= ~(1u << TIMER_GATE_BIT);
    TIMER4(TIMER_STATE) = 0u;

    TIMER4(TIMER_CONFIG) = TIMER4_CFG_VALUE;
    TIMER4(TIMER_COUNTBUF) = interval;
    TIMER4(TIMER_COUNTBUF2) = 0xFFFFFFFFu;
    TIMER4(TIMER_PRESCALER) = 0u;

    /* Start and load the compare buffer. */
    TIMER4(TIMER_STATE) = TIMER_STATE_START | TIMER_STATE_UPDATE;
}

void s5l_timer_irq(void) {
    uint32_t status = TIMER(TIMER_IRQSTATUS);

    if (status)
        TIMER(TIMER_IRQACK) = status;
    else
        TIMER(TIMER_IRQACK) = TIMER4_IRQ_BITS;
    TIMER(TIMER_IRQLATCH) = TIMER4_IRQ_BITS;

    /* PWM mode does not reload at DATA0; restart the match window. */
    TIMER4(TIMER_STATE) = 0u;
    TIMER4(TIMER_COUNTBUF) = interval;
    TIMER4(TIMER_STATE) = TIMER_STATE_START | TIMER_STATE_UPDATE;

    ticks++;
}

uint32_t s5l_timer_ticks(void) {
    return ticks;
}

uint32_t s5l_timer_hz(void) {
    return rate_hz;
}

/* arch_timer_* hooks for the generic kernel. */
static int started;

void arch_timer_init(uint32_t hz) {
    s5l_timer_init(hz);
}

void arch_timer_start(uint32_t hz) {
    s5l_timer_init(hz);
    started = 1;
}

int arch_timer_started(void) {
    return started;
}

uint64_t arch_timer_ticks(void) {
    return (uint64_t)ticks * ns_per_tick;
}

void arch_timer_irq_tick(void) {
}

void arch_timer_set_rate(uint32_t hz) {
    int was_started = started;
    s5l_timer_init(hz);
    started = was_started;
}

uint32_t arch_timer_clock_source(void) {
    return 1u;
}

uint32_t arch_timer_cycles_per_us(void) {
    return S5L_TIMER_FREQUENCY / 1000000u;
}
