.syntax unified
.arm

.section .text.vectors, "ax"
.align 5
.global _vectors

_vectors:
    b   _vec_reset
    b   _vec_undef
    b   _vec_svc
    b   _vec_prefetch
    b   _vec_data
    b   _vec_hyp
    b   _vec_irq
    b   _vec_fiq

_vec_reset:
    mov r0, #0
    mov r1, #0
    b   _vec_common
_vec_undef:
    mov r0, #1
    mov r1, lr
    b   _vec_check_user
_vec_svc:
    b   _svc_entry
_vec_prefetch:
    mov r0, #3
    mov r1, lr
    b   _vec_check_user
_vec_data:
    mov r0, #4
    mov r1, lr
    b   _vec_check_user
_vec_hyp:
    mov r0, #5
    mov r1, #0
    b   _vec_common
_vec_irq:
    b   _irq_entry
_vec_fiq:
    mov r0, #7
    mov r1, lr
    b   _vec_common

_vec_common:
    bl  arm_exception
1:  wfi
    b   1b

_vec_check_user:
    mrs r2, spsr
    and r2, r2, #0x1F
    cmp r2, #0x10
    beq _user_fault
    b   _vec_common

_user_fault:
    bl  arm_user_fault
    cps #0x13
    ldr r2, =arch_user_kernel_esp
    ldr sp, [r2]
    mov r3, #0
    str r3, [r2]
    ldr r2, =arch_user_exit_requested
    str r3, [r2]
    add sp, sp, #4
    pop {r4-r11, lr}
    cpsie i
    bx  lr

_irq_entry:
    sub     lr, lr, #4
    srsdb   sp!, #0x13
    cpsid   i
    cps     #0x13
    push    {r0-r12, lr}
    mov     r0, sp
    bl      arm_irq_dispatch
    mov     sp, r0
    pop     {r0-r12, lr}
    rfeia   sp!
.ltorg

_svc_entry:
    /* Only r0 returns a value: userspace expects r1-r3 to survive svc.
     * Eight registers keep the stack 8-byte aligned. */
    push    {r1-r6, r12, lr}
    cpsie   i
    mov     r12, r3
    mov     r4, r0
    mov     r5, r1
    mov     r6, r2
    mov     r0, r7
    mov     r1, r4
    mov     r2, r5
    mov     r3, r6
    sub     sp, sp, #8
    str     r12, [sp]
    bl      arm_syscall
    add     sp, sp, #8
    mov     r4, r0
    bl      task_preempt_point
    mov     r0, r4
    ldr     r2, =arch_user_exit_requested
    ldr     r2, [r2]
    cmp     r2, #0
    bne     .Lsvc_exit
    pop     {r1-r6, r12, lr}
    movs    pc, lr
.Lsvc_exit:
    ldr     r2, =arch_user_exit_requested
    mov     r3, #0
    str     r3, [r2]
    ldr     r2, =arch_user_kernel_esp
    ldr     sp, [r2]
    str     r3, [r2]
    add     sp, sp, #4
    pop     {r4-r11, lr}
    cpsie   i
    bx      lr
.ltorg

.section .note.GNU-stack, "", %progbits
