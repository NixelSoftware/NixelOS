#include "types.h"
#include "board.h"
#include "display.h"
#include "uart.h"
#include "gic.h"
#include "timer.h"
#include "i2c.h"
#include "touch.h"
#include "adi.h"

volatile uint32_t g_uart_ready;
volatile uint32_t g_dtb;
volatile uint32_t g_irq_count;
uint32_t g_timer_hz;

static inline uint32_t read_dfar(void)
{
    uint32_t value;
    __asm__ volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(value));
    return value;
}

static inline uint32_t read_ifar(void)
{
    uint32_t value;
    __asm__ volatile("mrc p15, 0, %0, c6, c0, 2" : "=r"(value));
    return value;
}

static inline uint32_t read_dfsr(void)
{
    uint32_t value;
    __asm__ volatile("mrc p15, 0, %0, c5, c0, 0" : "=r"(value));
    return value;
}

static inline uint32_t read_spsr(void)
{
    uint32_t value;
    __asm__ volatile("mrs %0, spsr" : "=r"(value));
    return value;
}

void goyave_irq_handler(void)
{
    uint32_t iar = goyave_gic_ack();
    uint32_t intid = iar & 0x3FFu;

    g_irq_count++;
    if (intid < 1020u) {
        goyave_gic_eoi(iar);
    }
}

static void draw_status(void)
{
    uint16_t bg = goyave_rgb(7, 12, 26);
    uint16_t gray = goyave_rgb(140, 156, 184);
    uint16_t title = goyave_rgb(235, 242, 255);
    uint16_t hw = 0;
    uint16_t fw = 0;
    goyave_touch_point_t point;
    uint32_t err = 0;

    point.status = 0;
    point.fingers = 0;
    point.x = 0;
    point.y = 0;
    point.pressure = 0;

    if (goyave_touch_read_id(&hw, &fw) != 0) {
        err = (uint32_t)goyave_i2c_last_error();
    }
    if (goyave_touch_read(&point) != 0) {
        err = (uint32_t)goyave_i2c_last_error();
    }

    goyave_display_text(24, 470, "ms", gray, bg, 1);
    goyave_display_hex(80, 470, goyave_millis(), title, bg, 1);
    goyave_display_text(220, 470, "err", gray, bg, 1);
    goyave_display_hex(276, 470, err, title, bg, 1);
    goyave_display_text(416, 470, "irq", gray, bg, 1);
    goyave_display_hex(472, 470, goyave_touch_irq_level(), title, bg, 1);

    goyave_display_text(24, 490, "hw", gray, bg, 1);
    goyave_display_hex(80, 490, hw, title, bg, 1);
    goyave_display_text(220, 490, "fw", gray, bg, 1);
    goyave_display_hex(276, 490, fw, title, bg, 1);

    goyave_display_text(24, 510, "st", gray, bg, 1);
    goyave_display_hex(80, 510, point.status, title, bg, 1);
    goyave_display_text(220, 510, "x", gray, bg, 1);
    goyave_display_hex(276, 510, point.x, title, bg, 1);
    goyave_display_text(416, 510, "y", gray, bg, 1);
    goyave_display_hex(472, 510, point.y, title, bg, 1);

    goyave_display_text(24, 530, "ctl", gray, bg, 1);
    goyave_display_hex(80, 530, goyave_i2c_ctl(), title, bg, 1);
    goyave_display_text(220, 530, "cmd", gray, bg, 1);
    goyave_display_hex(276, 530, goyave_i2c_cmd(), title, bg, 1);

    goyave_display_text(24, 548, "pw0", gray, bg, 1);
    goyave_display_hex(80, 548, goyave_adi_read(0x40038814u), title, bg, 1);
    goyave_display_text(220, 548, "pw1", gray, bg, 1);
    goyave_display_hex(276, 548, goyave_adi_read(0x4003882Cu), title, bg, 1);

    goyave_display_text(48, 566, "NixelOS on goyave - bare metal",
                        gray, bg, 1);
}

void arm_exception(int type, uint32_t lr)
{
    uint16_t bg = goyave_rgb(96, 0, 0);
    uint16_t fg = goyave_rgb(255, 236, 236);
    uint32_t far = (type == 3) ? read_ifar() : read_dfar();
    uint32_t fsr = read_dfsr();
    uint32_t spsr = read_spsr();

    if (goyave_display.base == 0) {
        goyave_display_init();
    }

    goyave_display_clear(bg);
    goyave_display_text(40, 60, "NixelOS ARM exception", fg, bg, 4);
    goyave_display_text(40, 140, "vector", fg, bg, 2);
    goyave_display_hex(220, 140, (uint32_t)type, fg, bg, 2);
    goyave_display_text(40, 180, "lr", fg, bg, 2);
    goyave_display_hex(220, 180, lr, fg, bg, 2);
    goyave_display_text(40, 220, "far", fg, bg, 2);
    goyave_display_hex(220, 220, far, fg, bg, 2);
    goyave_display_text(40, 260, "fsr", fg, bg, 2);
    goyave_display_hex(220, 260, fsr, fg, bg, 2);
    goyave_display_text(40, 300, "spsr", fg, bg, 2);
    goyave_display_hex(220, 300, spsr, fg, bg, 2);

    if (g_uart_ready != 0) {
        goyave_uart_write("\nEXCEPTION ");
        goyave_uart_hex((uint32_t)type);
        goyave_uart_write(" lr=");
        goyave_uart_hex(lr);
        goyave_uart_write(" far=");
        goyave_uart_hex(far);
        goyave_uart_write(" fsr=");
        goyave_uart_hex(fsr);
        goyave_uart_write("\n");
    }

    for (;;) {
        __asm__ volatile("wfi");
    }
}

void arm_main(uint32_t dtb)
{
    static const uint8_t bars[8][3] = {
        {255, 255, 255},
        {255, 255, 0},
        {0, 255, 255},
        {0, 255, 0},
        {255, 0, 255},
        {255, 0, 0},
        {0, 0, 255},
        {0, 0, 0}
    };
    uint32_t dtb_word = 0;
    uint32_t last_ms = 0;
    uint16_t bg;
    uint16_t title;
    uint16_t gray;
    uint16_t cyan;
    uint16_t green;
    int i;

    g_dtb = dtb;

    goyave_display_init();
    g_timer_hz = goyave_timer_start(1000);
    goyave_adi_init();
    goyave_touch_power_on();
    goyave_i2c_init();
    goyave_touch_init();

    bg = goyave_rgb(7, 12, 26);
    title = goyave_rgb(235, 242, 255);
    gray = goyave_rgb(140, 156, 184);
    cyan = goyave_rgb(0, 210, 255);
    green = goyave_rgb(0, 220, 120);

    goyave_display_clear(bg);

    for (i = 0; i < 8; i++) {
        goyave_display_rect(i * 128, 0, 128, 72,
                            goyave_rgb(bars[i][0], bars[i][1], bars[i][2]));
    }
    goyave_display_rect(0, 72, 1024, 4, cyan);

    goyave_display_text(48, 118, "NixelOS", title, bg, 6);
    goyave_display_text(48, 190, "Galaxy Tab 3 Lite VE 7.0", cyan, bg, 2);
    goyave_display_text(48, 222, "Spreadtrum SC8830 - goyave", gray, bg, 2);

    goyave_display_text(48, 282, "fb base", gray, bg, 2);
    goyave_display_hex(220, 282, goyave_display.base, title, bg, 2);

    goyave_display_text(48, 314, "pitch/bpp", gray, bg, 2);
    goyave_display_hex(220, 314, goyave_display.pitch, title, bg, 2);
    goyave_display_hex(420, 314, goyave_display.bpp, title, bg, 2);

    goyave_display_text(48, 346, "layer/ctrl", gray, bg, 2);
    goyave_display_hex(220, 346, goyave_display.layer, title, bg, 2);
    goyave_display_hex(420, 346, goyave_display.ctrl, title, bg, 2);

    goyave_display_text(48, 378, "disp size", gray, bg, 2);
    goyave_display_hex(220, 378, goyave_display.width, title, bg, 2);
    goyave_display_hex(420, 378, goyave_display.height, title, bg, 2);

    if (goyave_addr_in_ram(g_dtb)) {
        dtb_word = *(volatile uint32_t *)g_dtb;
    }

    goyave_display_text(48, 410, "dtb", gray, bg, 2);
    goyave_display_hex(220, 410, g_dtb, title, bg, 2);
    goyave_display_hex(420, 410, dtb_word, title, bg, 2);

    goyave_display_text(48, 442, "syscnt", gray, bg, 2);
    goyave_display_hex(220, 442, g_timer_hz, title, bg, 2);

    goyave_display_text(48, 452, "SPRD syscnt 1kHz  I2C1 100kHz  BT532 @0x20",
                        green, bg, 1);
    draw_status();

    goyave_uart_init(115200);
    g_uart_ready = 1;
    goyave_uart_write("\nNixelOS goyave (SM-T113 / SC8830) bring-up\n");
    goyave_uart_write("fb=");
    goyave_uart_hex(goyave_display.base);
    goyave_uart_write(" pitch=");
    goyave_uart_hex(goyave_display.pitch);
    goyave_uart_write(" bpp=");
    goyave_uart_hex(goyave_display.bpp);
    goyave_uart_write(" dtb=");
    goyave_uart_hex(g_dtb);
    goyave_uart_write("\n");

    for (;;) {
        uint32_t now = goyave_millis();

        if ((uint16_t)(now - last_ms) >= 100u) {
            last_ms = now;
            draw_status();
        }
    }
}
