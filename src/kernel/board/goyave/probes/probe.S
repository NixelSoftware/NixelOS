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
    b       _probe
.size _boot, . - _boot

.section .text.probe, "ax"
.type _probe, %function

_probe:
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

1:
    ldr     r2, =0x00FF0000
    bl      fill_screen
    bl      delay
    ldr     r2, =0x0000FF00
    bl      fill_screen
    bl      delay
    ldr     r2, =0x000000FF
    bl      fill_screen
    bl      delay
    b       1b

fill_screen:
    ldr     r0, =0x9EEF4000
    ldr     r1, =0x9EEF4000 + 0x258000
2:
    str     r2, [r0], #4
    cmp     r0, r1
    bne     2b
    bx      lr

delay:
    ldr     r3, =0x4000000
3:
    subs    r3, r3, #1
    bne     3b
    bx      lr

.ltorg
.size _probe, . - _probe
