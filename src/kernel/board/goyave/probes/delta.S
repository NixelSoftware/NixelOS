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
    b       _delta_probe
.size _boot, . - _boot

.section .text.probe, "ax"
.type _delta_probe, %function

_delta_probe:
    mov     r0, pc
    ldr     r1, =(_delta_probe + 8)
    sub     r0, r0, r1
    ldr     r2, =0x00FFFFFF
    cmp     r0, #0
    beq     color_green
    ldr     r3, =0xFFFF8000
    cmp     r0, r3
    beq     color_red
    ldr     r3, =0x80000000
    cmp     r0, r3
    beq     color_blue
    b       paint

color_green:
    ldr     r2, =0x0000FF00
    b       paint
color_red:
    ldr     r2, =0x00FF0000
    b       paint
color_blue:
    ldr     r2, =0x000000FF

paint:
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
2:
    str     r2, [r0], #4
    cmp     r0, r1
    bne     2b
3:
    b       3b

.ltorg
.size _delta_probe, . - _delta_probe
