#include "types.h"
#include "drivers/ps2.h"
#include "s3c_touch.h"

uint8_t ps2_controller_status(void) {
    return 0;
}

uint8_t ps2_controller_read_data(void) {
    return 0;
}

void ps2_mouse_initialize(void) {
    s3c_touch_init();
}

void ps2_controller_write(uint16_t port, uint8_t value) {
    (void)port;
    (void)value;
}
