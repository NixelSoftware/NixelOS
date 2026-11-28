#include "../../system/user/sys_api.h"

void user_main(const char* arguments) {
    (void)arguments;
    unsigned char* first = (unsigned char*)sys_memory_alloc(4096);
    unsigned char* second = (unsigned char*)sys_memory_alloc(4096);
    if (!first || !second) {
        static const char message[] = "memtest: alloc failed\n";
        sys_write(message, sizeof(message) - 1u);
        return;
    }
    int ok = first != second;
    for (int i = 0; i < 4096; i++) {
        first[i] = (unsigned char)i;
        second[i] = (unsigned char)(255 - i);
    }
    for (int i = 0; i < 4096; i++) {
        if (first[i] != (unsigned char)i) ok = 0;
        if (second[i] != (unsigned char)(255 - i)) ok = 0;
    }
    sys_memory_free(first);
    sys_memory_free(second);
    static const char pass[] = "memtest: ok\n";
    static const char fail[] = "memtest: data mismatch\n";
    sys_write(ok ? pass : fail, ok ? sizeof(pass) - 1u : sizeof(fail) - 1u);
}
