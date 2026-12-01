#include "types.h"
#include "s3c_vic.h"
#include "s3c_timer.h"
#include "task.h"
#include "arch/arch.h"

void *arm_irq_dispatch(void *frame) {
    uint32_t irq = s3c_vic_ack();

    if (irq == S3C_TIMER4_IRQ) {
        s3c_timer_irq();
        if (current_task)
            current_task->arch.esp = (uint32_t)frame;
        task_timer_tick();
        task_timer_irq_exit();
    }

    if (irq != 0xFFFFFFFFu)
        s3c_vic_eoi(irq);

    return current_task ? (void*)current_task->arch.esp : frame;
}
