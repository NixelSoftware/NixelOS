#include "../../system/user/sys_api.h"

void user_main(const char* arguments) {
    (void)arguments;
    volatile uint32_t* kernel = (volatile uint32_t*)0x40000000u;
    uint32_t value = *kernel;
    (void)value;
    static const char message[] = "crashtest: no fault\n";
    sys_write(message, sizeof(message) - 1u);
}
