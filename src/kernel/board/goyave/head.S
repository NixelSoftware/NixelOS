.syntax unified
.arm

.section .text.boot, "ax"
.global _boot
.type _boot, %function

_boot:
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b       1f
    .word   0x016f2818
    .word   0x00000000
    .word   0x005047a0
1:
    b       _boot_stub
.size _boot, . - _boot

.section .text.stub, "ax"
.type _boot_stub, %function

_boot_stub:
    mov     r0, pc
    ldr     r1, =(_boot_stub + 8)
    sub     r0, r0, r1
    cmp     r0, #0
    beq     3f

    mov     r6, r2
    mrc     p15, 0, r5, c1, c0, 0
    bic     r5, r5, #0x1000
    bic     r5, r5, #0x4
    mcr     p15, 0, r5, c1, c0, 0
    mov     r5, #0
    mcr     p15, 0, r5, c7, c5, 0
    mcr     p15, 0, r5, c7, c10, 4

    ldr     r1, =0x80008000
    add     r0, r1, r0
    ldr     r5, =0x005047a0
    cmp     r0, r1
    bcc     4f

    mov     r3, r1
2:
    ldr     r4, [r0], #4
    str     r4, [r3], #4
    subs    r5, r5, #4
    bne     2b
    b       5f

4:
    add     r0, r0, r5
    add     r3, r1, r5
6:
    ldr     r4, [r0, #-4]!
    str     r4, [r3, #-4]!
    subs    r5, r5, #4
    bne     6b

5:
    mov     r5, #0
    mcr     p15, 0, r5, c7, c5, 0
    mcr     p15, 0, r5, c7, c10, 4
    mov     r2, r6
    ldr     r0, =_start
    bx      r0
3:
    b       _start

.ltorg
.size _boot_stub, . - _boot_stub
