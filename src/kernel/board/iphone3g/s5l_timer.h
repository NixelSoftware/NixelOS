#ifndef BOARD_IPHONE3G_S5L_TIMER_H
#define BOARD_IPHONE3G_S5L_TIMER_H

#include "types.h"

/* Timer input is the fixed 12 MHz timebase (24 MHz clock / 2). */
#define S5L_TIMER_FREQUENCY 12000000u
#define S5L_TIMER_HZ        100u

void     s5l_timer_init(uint32_t hz);
void     s5l_timer_irq(void);
uint32_t s5l_timer_ticks(void);
uint32_t s5l_timer_hz(void);

#endif
