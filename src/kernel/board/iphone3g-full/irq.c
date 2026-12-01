#include "types.h"
#include "s5l_vic.h"
#include "s5l_timer.h"
#include "s5l_power.h"
#include "task.h"

extern void s5l_debug_heartbeat(uint32_t ticks);

void *arm_irq_dispatch(void *frame) {
    uint32_t irq = s5l_vic_ack();

    if (irq == S5L_VIC_TIMER_IRQ) {
        s5l_timer_irq();
        s5l_debug_heartbeat(s5l_timer_ticks());
        s5l_power_poll();
        if (current_task)
            current_task->arch.esp = (uint32_t)frame;
        task_timer_tick();
        task_timer_irq_exit();
    }

    s5l_vic_eoi();
    return current_task ? (void*)current_task->arch.esp : frame;
}
