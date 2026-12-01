#include "types.h"
#include "uart.h"
#include "s3c_vic.h"
#include "s3c_timer.h"
#include "s3c_lcd.h"
#include "mmu.h"
#include "arch/arch.h"
#include "task.h"

extern void kernel_main(const arch_boot_info_t* boot);

static void put_hex(uint32_t value) {
    static const char digits[] = "0123456789ABCDEF";
    s3c_uart_write("0x");
    for (int shift = 28; shift >= 0; shift -= 4)
        s3c_uart_putc(digits[(value >> shift) & 0xFu]);
}

void arm_user_fault(uint32_t vector, uint32_t lr) {
    (void)vector;
    (void)lr;
}

__attribute__((noreturn)) void arm_exception(uint32_t vector, uint32_t lr) {
    uint32_t far = 0;
    uint32_t fsr = 0;

    if (vector == 3u)
        __asm__ volatile ("mrc p15, 0, %0, c6, c0, 2" : "=r"(far));
    else if (vector == 4u)
        __asm__ volatile ("mrc p15, 0, %0, c6, c0, 0" : "=r"(far));
    __asm__ volatile ("mrc p15, 0, %0, c5, c0, 0" : "=r"(fsr));

    s3c_lcd_fill(0x00200000u);
    s3c_lcd_text(16, 16, "EXCEPTION", 0xFFFFFFu, 0, 2);
    s3c_lcd_hex(16, 56, vector, 0xFFFFFFu, 0, 2);
    s3c_lcd_hex(16, 92, lr, 0xFFFFFFu, 0, 2);
    s3c_lcd_hex(16, 128, far, 0xFFFFFFu, 0, 2);
    s3c_lcd_hex(16, 164, fsr, 0xFFFFFFu, 0, 2);

    for (;;)
        __asm__ volatile ("wfi");
}

__attribute__((noreturn)) void arm_main(uint32_t arg) {
    (void)arg;

    s3c_lcd_init();
    s3c_lcd_fill(0x00101828u);

    s3c_uart_init(115200);
    s3c_uart_write("\nNixelOS SMDK6410 Cruz\n");
    s3c_uart_write("LCD: base ");
    put_hex(s3c_lcd_base());
    s3c_uart_write(" ");
    put_hex(s3c_lcd_width());
    s3c_uart_write("x");
    put_hex(s3c_lcd_height());
    s3c_uart_write("\n");

    s3c_vic_init();
    s3c_uart_write("VIC: ready\n");

    arm_mmu_init();
    s3c_uart_write("MMU: SCTLR=");
    put_hex(arm_mmu_sctlr());
    s3c_uart_write("\n");

    arch_timer_start(S3C_TIMER_HZ);
    s3c_vic_enable(S3C_TIMER4_IRQ);
    arch_irq_enable();

    arch_boot_info_t boot = {0};
    boot.flags = 0u;
    boot.fb_addr = s3c_lcd_base();
    boot.fb_pitch = s3c_lcd_width() * 4u;
    boot.fb_bpp = 32;
    boot.fb_width = s3c_lcd_width();
    boot.fb_height = s3c_lcd_height();
    boot.region_count = 1;
    boot.regions[0].base = 0x50000000u;
    boot.regions[0].length = 0x10000000u;
    boot.regions[0].usable = 1;

    s3c_uart_write("Kernel: entering kernel_main\n");
    kernel_main(&boot);

    for (;;)
        __asm__ volatile ("wfi");
}
