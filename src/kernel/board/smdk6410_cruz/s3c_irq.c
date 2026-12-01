#include "types.h"
#include "s3c_irq.h"
#include "s3c_timer.h"
#include "s3c_vic.h"
#include "arch/arch.h"

void s3c_irq_dispatch(void) {
    uint32_t irq = s3c_vic_ack();

    if (irq == S3C_TIMER4_IRQ)
        s3c_timer_irq();

    if (irq != 0xFFFFFFFFu)
        s3c_vic_eoi(irq);
}

void arch_irq_enable(void) {
    __asm__ volatile ("cpsie i" : : : "memory");
}

void arch_irq_disable(void) {
    __asm__ volatile ("cpsid i" : : : "memory");
}

uint32_t arch_irq_save(void) {
    uint32_t cpsr;
    __asm__ volatile ("mrs %0, cpsr" : "=r"(cpsr));
    __asm__ volatile ("cpsid i" : : : "memory");
    return cpsr;
}

void arch_irq_restore(uint32_t state) {
    __asm__ volatile ("msr cpsr_c, %0" : : "r"(state) : "memory");
}

int arch_irq_were_enabled(uint32_t state) {
    return !(state & 0x80u);
}
