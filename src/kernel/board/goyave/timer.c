#include "timer.h"

#define AON_APB_EB0 (*(volatile uint32_t *)0xF5250000u)
#define SYS_CNT     (*(volatile uint32_t *)0xF520400Cu)

uint32_t goyave_timer_start(uint32_t hz)
{
    (void)hz;

    AON_APB_EB0 |= (1u << 10) | (1u << 9);
    return 1000;
}

uint32_t goyave_millis(void)
{
    return SYS_CNT & 0xFFFFu;
}
