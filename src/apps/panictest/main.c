#include "../../system/user/sys_api.h"

/* Root-only: deliberately crashes the kernel to test the panic screen.
 * Usage: sudo panictest [0|1|2|3]
 *   0 null-pointer page fault (default), 1 divide by zero,
 *   2 invalid opcode, 3 emergency_panic() */
void user_main(const char* arguments) {
    uint32_t mode = 0;
    if (arguments && arguments[0] >= '0' && arguments[0] <= '3') mode = (uint32_t)(arguments[0] - '0');
    static const char note[] = "panictest: triggering kernel panic...\n";
    (void)sys_write(note, sizeof(note) - 1u);
    if (sys_panic_test(mode) == SYS_ERR_PERMISSION) {
        static const char denied[] = "panictest: permission denied; run sudo panictest.\n";
        (void)sys_write(denied, sizeof(denied) - 1u);
    }
}
