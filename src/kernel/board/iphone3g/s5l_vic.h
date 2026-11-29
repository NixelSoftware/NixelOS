#ifndef BOARD_IPHONE3G_S5L_VIC_H
#define BOARD_IPHONE3G_S5L_VIC_H

#include "types.h"

/* S5L8900 VIC0 is a PL192; the timer lands on line 7. */
#define S5L_VIC_TIMER_IRQ 7u
#define S5L_VIC_MAX_IRQ   32u

int      s5l_vic_init(void);
uint32_t s5l_vic_id(void);
void     s5l_vic_enable(uint32_t irq);
void     s5l_vic_disable(uint32_t irq);
uint32_t s5l_vic_ack(void);
void     s5l_vic_eoi(void);

#endif
