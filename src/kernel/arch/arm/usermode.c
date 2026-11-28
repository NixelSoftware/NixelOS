#include "types.h"
#include "usermode.h"
#include "syscall.h"

uint32_t arm_syscall(uint32_t number, uint32_t a0, uint32_t a1, uint32_t a2,
                     uint32_t a3) {
    arch_syscall_t call;
    call.number = number;
    call.arg[0] = a0;
    call.arg[1] = a1;
    call.arg[2] = a2;
    call.arg[3] = a3;
    call.result = (uint32_t)-1;
    call.from_user = 1;
    syscall_dispatch(&call);
    return call.result;
}
