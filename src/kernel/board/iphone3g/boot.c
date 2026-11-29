#include "types.h"
#include "uart.h"
#include "s5l_vic.h"
#include "s5l_timer.h"
#include "s5l_lcd.h"
#include "s5l_ramdisk.h"
#include "s5l_power.h"
#include "arch/arch.h"

#define LCD_BG   0x0841u
#define LCD_FG   0xFFFFu
#define LCD_ACCENT 0x07FFu
#define LCD_OK   0x07E0u

static void draw_splash(void) {
    static const uint16_t bars[8] = {
        0xFFFFu, 0xFFE0u, 0x07FFu, 0x07E0u,
        0xF81Fu, 0xF800u, 0x001Fu, 0x0000u
    };

    s5l_lcd_fill(LCD_BG);
    for (int i = 0; i < 8; i++)
        s5l_lcd_rect(i * 40, 0, 40, 64, bars[i]);

    s5l_lcd_text(48, 120, "NixelOS", LCD_FG, LCD_BG, 4);
    s5l_lcd_text(88, 170, "iPhone 3G", LCD_FG, LCD_BG, 2);
    s5l_lcd_text(32, 210, "LCD bring-up", LCD_ACCENT, LCD_BG, 1);
    s5l_lcd_text(72, 235, "timer: 100 Hz  IRQ 7", LCD_FG, LCD_BG, 1);
    s5l_lcd_text(96, 270, "ticks:", LCD_FG, LCD_BG, 1);
    s5l_lcd_hex(144, 270, 0, LCD_OK, LCD_BG, 1);
    s5l_lcd_text(88, 286, "hold power: reboot", 0x8410u, LCD_BG, 1);
}

static void update_status(uint32_t ticks) {
    s5l_lcd_hex(144, 270, ticks, LCD_OK, LCD_BG, 1);
    s5l_lcd_rect(280, 270, 12, 12,
                 ((ticks / 50u) & 1u) ? LCD_OK : LCD_BG);
}

static void draw_ramdisk(void) {
    const s5l_ramdisk_header_t* header = s5l_ramdisk_header();

    s5l_lcd_rect(0, 300, 320, 180, 0x0000u);
    s5l_lcd_text(8, 306, "RAM disk", LCD_FG, 0x0000u, 1);

    if (!s5l_ramdisk_header_valid(header)) {
        s5l_lcd_text(8, 326, "not found at 0x09200000", 0xF800u, 0x0000u, 1);
        return;
    }

    char name[33];
    for (int i = 0; i < 32; i++)
        name[i] = header->name[i];
    name[32] = '\0';

    s5l_lcd_text(8, 326, name, 0xFFE0u, 0x0000u, 1);

    s5l_lcd_text(8, 342, "len", LCD_FG, 0x0000u, 1);
    s5l_lcd_hex(48, 342, header->length, LCD_FG, 0x0000u, 1);

    uint32_t sum = s5l_ramdisk_checksum(header);
    int ok = sum == header->checksum;

    s5l_lcd_text(8, 358, "sum", LCD_FG, 0x0000u, 1);
    s5l_lcd_hex(48, 358, sum, ok ? LCD_OK : 0xF800u, 0x0000u, 1);
    s5l_lcd_text(200, 358, ok ? "OK" : "BAD",
                 ok ? LCD_OK : 0xF800u, 0x0000u, 1);

    if (header->type != S5L_RAMDISK_TYPE_TEXT)
        return;

    const uint8_t* payload = s5l_ramdisk_payload(header);
    uint32_t offset = 0;
    int line = 0;

    while (offset < header->length && line < 10) {
        char text[40];
        int count = 0;

        while (offset < header->length && count < 39) {
            char ch = (char)payload[offset++];
            if (ch == '\n')
                break;
            if (ch == '\r')
                continue;
            text[count++] = ch;
        }
        text[count] = '\0';
        s5l_lcd_text(8, 376 + line * 10, text, LCD_FG, 0x0000u, 1);
        line++;
    }
}

__attribute__((noreturn)) void arm_exception(uint32_t vector, uint32_t lr) {
    s5l_uart_write("\nEXCEPTION vector=");
    s5l_uart_putc((char)('0' + vector));
    s5l_uart_write(" lr=");
    s5l_uart_hex(lr);
    s5l_uart_write("\n");
    for (;;)
        __asm__ volatile ("wfi");
}

__attribute__((noreturn)) void arm_main(uint32_t arg) {
    s5l_uart_init(115200);
    s5l_uart_write("\nNixelOS iPhone 3G bring-up\n");
    s5l_uart_write("entry argument: ");
    s5l_uart_hex(arg);
    s5l_uart_write("\n");

    s5l_lcd_init();
    s5l_uart_write("LCD: base ");
    s5l_uart_hex(s5l_lcd_base());
    s5l_uart_write(" ");
    s5l_uart_hex(s5l_lcd_width());
    s5l_uart_write("x");
    s5l_uart_hex(s5l_lcd_height());
    s5l_uart_write(" RGB565\n");
    draw_splash();
    draw_ramdisk();

    int vic = s5l_vic_init();
    s5l_uart_write("VIC: ");
    if (vic == 0) {
        s5l_uart_write("PL192 id ok\n");
    } else {
        s5l_uart_write("unexpected id ");
        s5l_uart_hex(s5l_vic_id());
        s5l_uart_write("\n");
    }

    arch_timer_start(S5L_TIMER_HZ);
    s5l_uart_write("timer: ");
    s5l_uart_hex(s5l_timer_hz());
    s5l_uart_write(" Hz, VIC IRQ ");
    s5l_uart_hex(S5L_VIC_TIMER_IRQ);
    s5l_uart_write("\n");

    s5l_vic_enable(S5L_VIC_TIMER_IRQ);
    s5l_uart_write("waiting for timer IRQ...\n");
    s5l_power_init();
    arch_irq_enable();

    uint32_t last = 0;
    uint32_t last_draw = 0;
    for (;;) {
        uint32_t now = s5l_timer_ticks();
        if (now == last)
            continue;

        last = now;
        s5l_power_poll();
        s5l_uart_putc('.');
        if ((now % 100u) == 0) {
            s5l_uart_write("\ntick ");
            s5l_uart_hex(now);
            s5l_uart_write("\n");
        }

        if (now - last_draw >= 50u) {
            last_draw = now;
            update_status(now);
        }
    }
}
