#include "types.h"
#include "virtio_input.h"
#include "drivers/ps2.h"
#include "../../../system/services/input/input.h"

#define EV_SYN 0u
#define EV_KEY 1u
#define EV_ABS 3u
#define ABS_X 0u
#define ABS_Y 1u
#define BTN_LEFT 0x110u
#define BTN_RIGHT 0x111u
#define BTN_MIDDLE 0x112u

#define KEY_QUEUE 64u

static uint8_t key_queue[KEY_QUEUE];
static unsigned key_head, key_tail;

static int32_t abs_x = -1, abs_y = -1;
static uint8_t buttons;
static int abs_dirty, button_dirty;

static int key_push(uint8_t value) {
    unsigned next = (key_head + 1u) % KEY_QUEUE;
    if (next == key_tail) return 0;
    key_queue[key_head] = value;
    key_head = next;
    return 1;
}

static int key_pop(void) {
    if (key_tail == key_head) return -1;
    uint8_t value = key_queue[key_tail];
    key_tail = (key_tail + 1u) % KEY_QUEUE;
    return value;
}

static uint16_t set1_scancode(uint16_t code, int* extended) {
    *extended = 0;
    if (code >= 2u && code <= 11u) return (uint16_t)(0x02u + (code - 2u));
    if (code >= 16u && code <= 25u) return (uint16_t)(0x10u + (code - 16u));
    if (code >= 30u && code <= 38u) return (uint16_t)(0x1Eu + (code - 30u));
    if (code >= 44u && code <= 50u) return (uint16_t)(0x2Cu + (code - 44u));
    if (code >= 59u && code <= 68u) return (uint16_t)(0x3Bu + (code - 59u));
    if (code >= 71u && code <= 83u) return (uint16_t)(0x47u + (code - 71u));
    if (code >= 87u && code <= 88u) return (uint16_t)(0x57u + (code - 87u));

    switch (code) {
        case 1u: return 0x01;
        case 12u: return 0x0C;
        case 13u: return 0x0D;
        case 14u: return 0x0E;
        case 15u: return 0x0F;
        case 26u: return 0x1A;
        case 27u: return 0x1B;
        case 28u: return 0x1C;
        case 29u: return 0x1D;
        case 39u: return 0x27;
        case 40u: return 0x28;
        case 41u: return 0x29;
        case 42u: return 0x2A;
        case 43u: return 0x2B;
        case 51u: return 0x33;
        case 52u: return 0x34;
        case 53u: return 0x35;
        case 54u: return 0x36;
        case 55u: return 0x37;
        case 56u: return 0x38;
        case 57u: return 0x39;
        case 58u: return 0x3A;
        case 69u: return 0x45;
        case 70u: return 0x46;
        case 96u: *extended = 1; return 0x1C;
        case 97u: *extended = 1; return 0x1D;
        case 98u: *extended = 1; return 0x35;
        case 99u: *extended = 1; return 0x37;
        case 100u: *extended = 1; return 0x38;
        case 102u: *extended = 1; return 0x47;
        case 103u: *extended = 1; return 0x48;
        case 104u: *extended = 1; return 0x49;
        case 105u: *extended = 1; return 0x4B;
        case 106u: *extended = 1; return 0x4D;
        case 107u: *extended = 1; return 0x4F;
        case 108u: *extended = 1; return 0x50;
        case 109u: *extended = 1; return 0x51;
        case 110u: *extended = 1; return 0x52;
        case 111u: *extended = 1; return 0x53;
        default: return 0;
    }
}

static void handle_event(const virtio_input_event_t* event) {
    if (event->type == EV_ABS) {
        if (event->code == ABS_X) { abs_x = event->value; abs_dirty = 1; }
        else if (event->code == ABS_Y) { abs_y = event->value; abs_dirty = 1; }
        return;
    }
    if (event->type != EV_KEY) return;
    if (event->code >= BTN_LEFT && event->code <= BTN_MIDDLE) {
        uint8_t bit = event->code == BTN_LEFT ? 1u :
                      event->code == BTN_RIGHT ? 2u : 4u;
        if (event->value) buttons |= bit;
        else buttons &= (uint8_t)~bit;
        button_dirty = 1;
        return;
    }
    int extended;
    uint16_t code = set1_scancode(event->code, &extended);
    if (!code) return;
    if (extended) key_push(0xE0);
    key_push((uint8_t)(event->value ? code : (code | 0x80u)));
}

static void enqueue_pointer(void) {
    if (!abs_dirty && !button_dirty) return;
    int32_t width = screen_width > 0 ? screen_width : 640;
    int32_t height = screen_height > 0 ? screen_height : 480;
    int32_t x = abs_x < 0 ? width / 2 : abs_x;
    int32_t y = abs_y < 0 ? height / 2 : abs_y;
    x = (x * (width - 1)) / 32767;
    y = (y * (height - 1)) / 32767;
    if (x < 0) x = 0;
    if (x >= width) x = width - 1;
    if (y < 0) y = 0;
    if (y >= height) y = height - 1;
    os_input_event_t event = {0};
    event.type = OS_INPUT_MOUSE_ABS;
    event.mouse_x = x;
    event.mouse_y = y;
    event.mouse_buttons = buttons;
    input_enqueue_event(&event);
    abs_dirty = button_dirty = 0;
}

static void pump(void) {
    virtio_input_event_t events[16];
    for (uint32_t device = 0; device < virtio_input_device_count(); device++) {
        int count;
        while ((count = virtio_input_poll_raw(device, events, 16)) > 0)
            for (int i = 0; i < count; i++) handle_event(&events[i]);
    }
    enqueue_pointer();
}

uint8_t ps2_controller_status(void) {
    pump();
    return key_tail != key_head ? 0x01u : 0;
}

uint8_t ps2_controller_read_data(void) {
    pump();
    int value = key_pop();
    return value < 0 ? 0 : (uint8_t)value;
}

void ps2_mouse_initialize(void) { }

void ps2_controller_write(uint16_t port, uint8_t value) {
    (void)port;
    (void)value;
}
