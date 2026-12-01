#ifndef BOARD_SMDK6410_S3C_TIMER_H
#define BOARD_SMDK6410_S3C_TIMER_H

#include "types.h"

#define S3C_TIMER_HZ 100u

void     s3c_timer_init(uint32_t hz);
void     s3c_timer_irq(void);
uint32_t s3c_timer_ticks(void);
uint32_t s3c_timer_hz(void);

#endif
