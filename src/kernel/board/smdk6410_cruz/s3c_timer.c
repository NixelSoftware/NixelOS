#include "types.h"
#include "s3c_timer.h"
#include "arch/arch.h"
#include "s3c_lcd.h"

extern void s3c_touch_debug_heartbeat(void);

/* S3C6410 PWM timer block. Timer 4 is used as the system tick. */
#define TIMER_BASE 0x7F006000u
#define TIMER_REG(offset) (*(volatile uint32_t*)(TIMER_BASE + (offset)))

#define TCFG0       0x00u
#define TCFG1       0x04u
#define TCON        0x08u
#define TCNTB4      0x3Cu
#define TCNTO4      0x40u
#define TINT_CSTAT  0x44u

#define TCON_T4_START     (1u << 20)
#define TCON_T4_MANUAL    (1u << 21)
#define TCON_T4_RELOAD    (1u << 22)
#define TINT_T4_ENABLE    (1u << 4)
#define TINT_T4_STATUS    (1u << 9)

#define PCLK_HZ      66500000u
#define PRESCALER    65u
#define TIMER_CLK    (PCLK_HZ / (PRESCALER + 1u))

static uint32_t interval = TIMER_CLK / S3C_TIMER_HZ;
static uint32_t rate_hz = S3C_TIMER_HZ;
static uint32_t ns_per_tick = 1000000000u / S3C_TIMER_HZ;
static volatile uint32_t ticks;

static void timer_set_interval(uint32_t hz) {
    if (hz == 0)
        hz = 1;
    uint64_t elapsed = (uint64_t)ticks * ns_per_tick;
    rate_hz = hz;
    ns_per_tick = 1000000000u / hz;
    ticks = (uint32_t)(elapsed / (ns_per_tick ? ns_per_tick : 1u));
    interval = TIMER_CLK / hz;
    if (interval == 0)
        interval = 1;
}

void s3c_timer_init(uint32_t hz) {
    timer_set_interval(hz);

    /* Prescaler 1 (bits 15:8) feeds timers 2-4; MUX4 = /1. */
    TIMER_REG(TCFG0) = (TIMER_REG(TCFG0) & ~0xFF00u) | (PRESCALER << 8);
    TIMER_REG(TCFG1) &= ~(0xFu << 16);

    TIMER_REG(TCON) &= ~(TCON_T4_START | TCON_T4_MANUAL | TCON_T4_RELOAD);
    TIMER_REG(TCNTB4) = interval;
    TIMER_REG(TCON) |= TCON_T4_MANUAL;
    TIMER_REG(TCON) &= ~TCON_T4_MANUAL;
    TIMER_REG(TINT_CSTAT) |= TINT_T4_ENABLE;
    TIMER_REG(TCON) |= TCON_T4_RELOAD | TCON_T4_START;
}

void s3c_timer_irq(void) {
    TIMER_REG(TINT_CSTAT) |= TINT_T4_STATUS;
    ticks++;
    if ((ticks % 100u) == 0) {
        char text[16];
        char digits[10];
        int count = 0;
        uint32_t value = ticks;
        int pos = 0;
        text[pos++] = 'T';
        text[pos++] = ':';
        do {
            digits[count++] = (char)('0' + value % 10u);
            value /= 10u;
        } while (value && count < 10);
        while (count)
            text[pos++] = digits[--count];
        text[pos] = 0;
        s3c_lcd_rect(2, 2, 80, 12, 0);
        s3c_lcd_text(4, 4, text, 0xFFFFFFu, 0, 1);
        s3c_touch_debug_heartbeat();
    }
}

uint32_t s3c_timer_ticks(void) {
    return ticks;
}

uint32_t s3c_timer_hz(void) {
    return rate_hz;
}

static int started;

void arch_timer_init(uint32_t hz) {
    s3c_timer_init(hz);
}

void arch_timer_start(uint32_t hz) {
    s3c_timer_init(hz);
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
    s3c_timer_init(hz);
    started = was_started;
}

uint32_t arch_timer_clock_source(void) {
    return 1u;
}

uint32_t arch_timer_cycles_per_us(void) {
    return TIMER_CLK / 1000000u;
}
