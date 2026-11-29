#include "types.h"
#include "uart.h"
#include "s5l_vic.h"
#include "s5l_timer.h"
#include "s5l_lcd.h"
#include "s5l_power.h"
#include "mmu.h"
#include "arch/arch.h"
#include "task.h"
#include "../../../system/graphics/dialog/crash_dialog.h"

extern user_crash_info_t last_user_crash;
extern void kernel_main(const arch_boot_info_t* boot);

void arm_user_fault(uint32_t vector, uint32_t lr) {
    uint32_t far = 0, fsr;
    if (vector == 3u)
        __asm__ volatile ("mrc p15, 0, %0, c6, c0, 2" : "=r"(far));
    else
        __asm__ volatile ("mrc p15, 0, %0, c6, c0, 0" : "=r"(far));
    __asm__ volatile ("mrc p15, 0, %0, c5, c0, 0" : "=r"(fsr));
    last_user_crash.active = 1;
    last_user_crash.vector = vector;
    last_user_crash.eip = lr - 4u;
    last_user_crash.err_code = fsr;
    last_user_crash.cr2 = far;
    arch_user_exit_requested = 0;
}

static void put_hex(uint32_t value) {
    static const char digits[] = "0123456789ABCDEF";
    s5l_uart_write("0x");
    for (int shift = 28; shift >= 0; shift -= 4)
        s5l_uart_putc(digits[(value >> shift) & 0xFu]);
}

__attribute__((noreturn)) void arm_exception(uint32_t vector, uint32_t lr) {
    uint32_t ifar, dfar, fsr, spsr;
    __asm__ volatile ("mrc p15, 0, %0, c6, c0, 2" : "=r"(ifar));
    __asm__ volatile ("mrc p15, 0, %0, c6, c0, 0" : "=r"(dfar));
    __asm__ volatile ("mrc p15, 0, %0, c5, c0, 0" : "=r"(fsr));
    __asm__ volatile ("mrs %0, spsr" : "=r"(spsr));
    s5l_uart_write("\nEXCEPTION ");
    s5l_uart_putc((char)('0' + vector));
    s5l_uart_write(" lr=");
    put_hex(lr);
    s5l_uart_write(" ifar=");
    put_hex(ifar);
    s5l_uart_write(" dfar=");
    put_hex(dfar);
    s5l_uart_write(" fsr=");
    put_hex(fsr);
    s5l_uart_write(" spsr=");
    put_hex(spsr);
    if (current_task) {
        s5l_uart_write(" task=");
        s5l_uart_write(current_task->name);
    }
    s5l_uart_write("\n");
    for (;;)
        __asm__ volatile ("wfi");
}

__attribute__((noreturn)) void arm_main(uint32_t arg) {
    s5l_uart_init(115200);
    s5l_uart_write("\nNixelOS iPhone 3G bring-up\n");
    s5l_uart_write("entry argument: ");
    put_hex(arg);
    s5l_uart_write("\n");

    s5l_lcd_init();
    s5l_uart_write("LCD: base ");
    put_hex(s5l_lcd_base());
    s5l_uart_write(" ");
    put_hex(s5l_lcd_width());
    s5l_uart_write("x");
    put_hex(s5l_lcd_height());
    s5l_uart_write("\n");

    s5l_vic_init();
    s5l_uart_write("VIC: ready\n");

    arm_mmu_init();
    s5l_uart_write("MMU: SCTLR=");
    put_hex(arm_mmu_sctlr());
    s5l_uart_write("\n");

    arch_timer_start(100);
    s5l_vic_enable(S5L_VIC_TIMER_IRQ);
    s5l_power_init();

    arch_boot_info_t boot = {0};
    boot.fb_addr = s5l_lcd_base();
    boot.fb_pitch = s5l_lcd_width() * 2u;
    boot.fb_bpp = 16;
    boot.fb_width = s5l_lcd_width();
    boot.fb_height = s5l_lcd_height();
    boot.region_count = 1;
    boot.regions[0].base = 0x08000000u;
    boot.regions[0].length = 0x08000000u;
    boot.regions[0].usable = 1;

    s5l_uart_write("Kernel: entering kernel_main\n");
    kernel_main(&boot);

    for (;;)
        __asm__ volatile ("wfi");
}
