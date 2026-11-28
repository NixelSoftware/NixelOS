.syntax unified
.arm

.section .app_header, "a"
.global _app_header
_app_header:
    .word 0x31505041
    .byte 4, 0, 0, 0
    .word __text_end
    .word __data_end
    .word __bss_end
    .word 0
    .word 0
    .word 0

.section .text, "ax"
.global _start
.extern user_main

_start:
    ldr     r0, [sp, #4]
    bl      user_main
    mov     r0, #0
    mov     r7, #3
    svc     #0
1:  b       1b

.section .note.GNU-stack, "", %progbits
