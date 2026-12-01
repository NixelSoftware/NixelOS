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
    b       _state_probe
.size _boot, . - _boot

.section .text.probe, "ax"
.type _state_probe, %function

_state_probe:
    mov     r0, pc
    ldr     r1, =(_state_probe + 8)
    sub     r0, r0, r1

    mov     r9, #4
    cmp     r0, #0
    moveq   r9, #1
    ldr     r3, =0xFFFF8000
    cmp     r0, r3
    moveq   r9, #2
    ldr     r3, =0x80000000
    cmp     r0, r3
    moveq   r9, #3

    mrc     p15, 0, r4, c1, c0, 0
    and     r4, r4, #1
    mov     r11, #2
    cmp     r4, #0
    moveq   r11, #1

    ldr     r8, =0xF5122000
    ldr     r0, =0x8035
    str     r0, [r8, #0x40]
    ldr     r0, =0xFF
    str     r0, [r8, #0x54]
    ldr     r0, =0x02580400
    str     r0, [r8, #0x48]
    str     r0, [r8, #0x04]
    ldr     r0, =1024
    str     r0, [r8, #0x4C]
    ldr     r0, =0
    str     r0, [r8, #0x50]
    str     r0, [r8, #0x20]
    ldr     r0, =0x9EEF4000
    str     r0, [r8, #0x44]
    ldr     r1, [r8, #0x80]
    orr     r1, r1, #0x20
    str     r1, [r8, #0x80]
    ldr     r1, [r8, #0x00]
    orr     r1, r1, #0x10
    str     r1, [r8, #0x00]

    ldr     r0, =0x9EEF4000
    ldr     r1, =0x9EEF4000 + 0x258000
    mov     r2, #0
    bl      fill

    mov     r10, #0
top_loop:
    cmp     r10, r9
    bge     top_done
    mov     r4, r10
    mov     r5, #70
    mul     r4, r4, r5
    add     r4, r4, #40
    mov     r5, #4096
    mul     r4, r4, r5
    ldr     r0, =0x9EEF4000
    add     r0, r0, r4
    add     r1, r0, #0x0A0000
    ldr     r2, =0x00FFFFFF
    bl      fill
    add     r10, r10, #1
    b       top_loop

top_done:
    mov     r10, #0
bot_loop:
    cmp     r10, r11
    bge     done
    mov     r4, r10
    mov     r5, #70
    mul     r4, r4, r5
    add     r4, r4, #400
    mov     r5, #4096
    mul     r4, r4, r5
    ldr     r0, =0x9EEF4000
    add     r0, r0, r4
    add     r1, r0, #0x0A0000
    ldr     r2, =0x00FFFFFF
    bl      fill
    add     r10, r10, #1
    b       bot_loop

done:
    b       done

fill:
    str     r2, [r0], #4
    cmp     r0, r1
    bne     fill
    bx      lr

.ltorg
.size _state_probe, . - _state_probe
