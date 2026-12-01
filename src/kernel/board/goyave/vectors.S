.syntax unified
.arm

.section .text, "ax"
.align 5
.global _vectors
.type _vectors, %function

_vectors:
    b       _vec_reset
    b       _vec_undef
    b       _vec_svc
    b       _vec_prefetch
    b       _vec_data
    b       _vec_hyp
    b       _vec_irq
    b       _vec_fiq

_vec_reset:
    mov     r0, #0
    mov     r1, #0
    b       _vec_common

_vec_undef:
    mov     r0, #1
    mov     r1, lr
    b       _vec_common

_vec_svc:
    mov     r0, #2
    mov     r1, lr
    b       _vec_common

_vec_prefetch:
    mov     r0, #3
    mov     r1, lr
    b       _vec_common

_vec_data:
    mov     r0, #4
    mov     r1, lr
    b       _vec_common

_vec_hyp:
    mov     r0, #5
    mov     r1, lr
    b       _vec_common

_vec_irq:
    sub     lr, lr, #4
    stmdb   sp!, {r0-r3, r12, lr}
    bl      goyave_irq_handler
    ldmia   sp!, {r0-r3, r12, lr}
    movs    pc, lr

_vec_fiq:
    mov     r0, #7
    mov     r1, lr
    b       _vec_common

_vec_common:
    bl      arm_exception
1:
    wfi
    b       1b
.size _vectors, . - _vectors
