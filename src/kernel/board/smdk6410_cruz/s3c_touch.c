#include "types.h"
#include "s3c_touch.h"
#include "s3c_lcd.h"
#include "../../../kernel/drivers/display.h"
#include "../../../kernel/drivers/display/font.h"
#include "arch/arch.h"
#include "task.h"
#include "virtio_blk.h"
extern int nixinit_has_wm(void);
extern int fs_root_mounted(void);
#include "../../../system/services/input/input.h"

#define ADC_BASE 0x7E00B000u

#define ADCCON   0x00u
#define ADCTSC   0x04u
#define ADCDLY   0x08u
#define ADCDAT0  0x0Cu
#define ADCDAT1  0x10u
#define ADCCLRINT 0x18u
#define ADCCLRINTPNDNUP 0x20u

#define CLK_GATE_PCLK 0x7E00F034u
#define PCLK_TSADC_BIT 12u

#define ADCCON_ECFLG        (1u << 15)
#define ADCCON_PRSCEN       (1u << 14)
#define ADCCON_PRSCVL(x)    (((x) & 0xFFu) << 6)
#define ADCCON_ENABLE_START (1u << 0)

#define ADCTSC_YM_SEN  (1u << 7)
#define ADCTSC_YP_SEN  (1u << 6)
#define ADCTSC_XM_SEN  (1u << 5)
#define ADCTSC_XP_SEN  (1u << 4)
#define ADCTSC_PULL_UP_DISABLE (1u << 3)
#define ADCTSC_AUTO_PST (1u << 2)
#define ADCTSC_XY_PST(x) ((x) & 0x3u)

#define AUTOPST (ADCTSC_YM_SEN | ADCTSC_YP_SEN | ADCTSC_XP_SEN | \
                 ADCTSC_AUTO_PST | ADCTSC_XY_PST(0))

#define RAW_MAX 4095

static inline void adc_store(uint32_t offset, uint32_t value) {
    *(volatile uint32_t*)(ADC_BASE + offset) = value;
}

static inline uint32_t adc_load(uint32_t offset) {
    return *(volatile uint32_t*)(ADC_BASE + offset);
}

void s3c_touch_init(void) {
    *(volatile uint32_t*)CLK_GATE_PCLK |= (1u << PCLK_TSADC_BIT);

    adc_store(ADCCON, ADCCON_PRSCEN | ADCCON_PRSCVL(49));
    adc_store(ADCDLY, 10000u);
    adc_store(ADCTSC, ADCTSC_PULL_UP_DISABLE | AUTOPST);
    adc_store(ADCCLRINT, 0);
    adc_store(ADCCLRINTPNDNUP, 0);
}

static int read_sample(uint32_t* x, uint32_t* y, int* down, int* completed) {
    adc_store(ADCTSC, ADCTSC_PULL_UP_DISABLE | AUTOPST);
    adc_store(ADCCON, adc_load(ADCCON) | ADCCON_ENABLE_START);

    uint64_t start = arch_timer_ticks();
    int ready = 0;
    while (arch_timer_ticks() - start < 20000000ull) {
        if (adc_load(ADCCON) & ADCCON_ECFLG) {
            ready = 1;
            break;
        }
    }

    adc_store(ADCCLRINT, 0);
    adc_store(ADCCLRINTPNDNUP, 0);

    uint32_t data0 = adc_load(ADCDAT0);
    uint32_t data1 = adc_load(ADCDAT1);

    if (completed)
        *completed = ready;

    *x = data0 & 0xFFFu;
    *y = data1 & 0xFFFu;
    *down = ((data0 & (1u << 15)) == 0) && ((data1 & (1u << 15)) == 0);
    return 0;
}

static volatile uint32_t dbg_adccon;
static volatile uint32_t dbg_dat0;
static volatile uint32_t dbg_dat1;
static volatile uint8_t dbg_down;
static volatile uint8_t dbg_completed;
static volatile uint8_t dbg_seen;
static volatile uint32_t dbg_polls;
extern volatile uint32_t wm_poll_count;
extern volatile uint32_t cruz_main_stage;
extern volatile int32_t cruz_login_pid;
extern volatile int32_t current_task_id;
extern volatile uint32_t cruz_desktop_stage;
extern volatile uint32_t cruz_session_stage;
static char* append_hex(char* out, uint32_t value);

void s3c_touch_debug_heartbeat(void) {
    char text[96];
    char* p = text;
    static const char digits[] = "0123456789abcdef";

    *p++ = 'P';
    *p++ = ':';
    uint32_t value = dbg_polls;
    char rev[10];
    int n = 0;
    do { rev[n++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (n) *p++ = rev[--n];

    *p++ = ' ';
    *p++ = 'S';
    *p++ = ':';
    value = cruz_main_stage;
    n = 0;
    do { rev[n++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (n) *p++ = rev[--n];
    *p++ = ' ';
    *p++ = 'H';
    *p++ = ':';
    value = (uint32_t)nixinit_has_wm();
    *p++ = (char)('0' + (value ? 1 : 0));
    *p++ = ' ';
    *p++ = 'F';
    *p++ = ':';
    value = (uint32_t)fs_root_mounted();
    *p++ = (char)('0' + (value ? 1 : 0));
    *p++ = ' ';
    *p++ = 'V';
    *p++ = ':';
    value = (uint32_t)virtio_blk_sectors();
    n = 0;
    do { rev[n++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (n) *p++ = rev[--n];
    *p++ = ' ';
    *p++ = 'A';
    *p++ = ':';
    value = cruz_session_stage;
    n = 0;
    do { rev[n++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (n) *p++ = rev[--n];
    *p++ = ' ';
    *p++ = 'D';
    *p++ = ':';
    value = cruz_desktop_stage;
    n = 0;
    do { rev[n++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (n) *p++ = rev[--n];
    *p++ = ' ';
    *p++ = 'W';
    *p++ = ':';
    value = wm_poll_count;
    n = 0;
    do { rev[n++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (n) *p++ = rev[--n];
    (void)append_hex;
    *p = 0;

    *p++ = ' ';
    *p++ = 'Q';
    *p++ = ':';
    for (int id = 0; id < 8; id++) {
        int state = task_state_of(id);
        *p++ = (char)('0' + (state < 0 ? 9 : state));
    }
    *p = 0;

    int length = (int)(p - text);
    int width = (int)s3c_lcd_width();
    int x = width - length * 8 - 4;
    if (x < 4) x = 4;
    s3c_lcd_rect(x - 2, 2, length * 8 + 4, 12, 0x00000000u);
    s3c_lcd_text(x, 4, text, 0x00FFFF00u, 0, 1);

    if (current_task) {
        char name[9];
        int n = 0;
        while (n < 8 && current_task->name[n]) { name[n] = current_task->name[n]; n++; }
        name[n] = 0;
        s3c_lcd_text(4, 18, name, 0x00FFFF00u, 0x00000000u, 1);
    }
}

static char* append_hex(char* out, uint32_t value) {
    static const char digits[] = "0123456789abcdef";
    *out++ = '0';
    *out++ = 'x';
    for (int shift = 28; shift >= 0; shift -= 4)
        *out++ = digits[(value >> shift) & 0xFu];
    return out;
}

void s3c_touch_debug_draw(void) {
    if (!dbg_seen)
        return;

    char text[80];
    char* p = text;

    const char* state = dbg_completed ? "OK " : "TO ";
    while (*state)
        *p++ = *state++;
    *p++ = 'C';
    *p++ = ':';
    p = append_hex(p, dbg_adccon);
    *p++ = ' ';
    *p++ = 'D';
    *p++ = '0';
    *p++ = ':';
    p = append_hex(p, dbg_dat0);
    *p++ = ' ';
    *p++ = 'D';
    *p++ = '1';
    *p++ = ':';
    p = append_hex(p, dbg_dat1);
    *p++ = ' ';
    if (dbg_down) {
        *p++ = 'D';
        *p++ = 'O';
        *p++ = 'W';
        *p++ = 'N';
    } else {
        *p++ = 'U';
        *p++ = 'P';
    }
    *p = 0;

    text_rect_t clip = display_set_clip(
        (text_rect_t){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT});
    display_fill_rect(SCREEN_WIDTH - 300, SCREEN_HEIGHT - 14, 300, 14, 0x000000u);
    draw_string(SCREEN_WIDTH - 298, SCREEN_HEIGHT - 13, text, 0x00FFFF00u);
    display_set_clip(clip);
}

void s3c_touch_poll(void) {
    static uint32_t last_sample;
    static uint8_t last_down;
    static uint32_t sample_count;

    uint32_t now = (uint32_t)(arch_timer_ticks() / 1000000u);
    if (now == last_sample)
        return;
    last_sample = now;

    uint32_t raw_x, raw_y;
    int down, completed;
    dbg_polls++;
    if (read_sample(&raw_x, &raw_y, &down, &completed))
        return;

    dbg_adccon = adc_load(ADCCON);
    dbg_dat0 = adc_load(ADCDAT0);
    dbg_dat1 = adc_load(ADCDAT1);
    dbg_down = (uint8_t)down;
    dbg_completed = (uint8_t)completed;
    dbg_seen = 1;
    (void)sample_count;

    int32_t screen_x = (int32_t)(raw_x * (uint32_t)SCREEN_WIDTH / RAW_MAX);
    int32_t screen_y = (int32_t)(raw_y * (uint32_t)SCREEN_HEIGHT / RAW_MAX);

    if (screen_x >= SCREEN_WIDTH) screen_x = SCREEN_WIDTH - 1;
    if (screen_y >= SCREEN_HEIGHT) screen_y = SCREEN_HEIGHT - 1;

    if (down || last_down) {
        os_input_event_t event = {0};
        event.type = OS_INPUT_MOUSE_ABS;
        event.mouse_x = screen_x;
        event.mouse_y = screen_y;
        event.mouse_buttons = down ? 1u : 0u;
        input_enqueue_event(&event);
    }

    last_down = (uint8_t)down;
}
