.syntax unified
.arm
.section .text.start, "ax"
.global _start
_start:
    cpsid   if
    @ Give each exception mode its own stack, then end up in SVC.
    cps     #0x17                  @ ABT
    ldr     sp, =0x01FC0000
    cps     #0x1b                  @ UND
    ldr     sp, =0x01FB0000
    cps     #0x12                  @ IRQ
    ldr     sp, =0x01FA0000
    cps     #0x11                  @ FIQ
    ldr     sp, =0x01F90000
    cps     #0x13                  @ SVC
    ldr     sp, =0x02000000
    mrc     p15, 0, r0, c1, c0, 0
    bic     r0, r0, #0x2000        @ V=0: use VBAR
    bic     r0, r0, #0x1000        @ I-cache off
    bic     r0, r0, #0x4           @ D-cache off
    bic     r0, r0, #0x1           @ MMU off
    mcr     p15, 0, r0, c1, c0, 0
    mov     r0, #0
    mcr     p15, 0, r0, c7, c5, 0  @ invalidate I-cache
    mcr     p15, 0, r0, c7, c5, 6  @ invalidate branch predictor
    dsb
    isb
    ldr     r0, =klte_vectors
    mcr     p15, 0, r0, c12, c0, 0 @ VBAR
    ldr     r0, =__bss_start
    ldr     r1, =__bss_end
    mov     r2, #0
1:  cmp     r0, r1
    strlo   r2, [r0], #4
    blo     1b
    bl      klte_main
2:  wfi
    b       2b

.balign 32
.global klte_vectors
klte_vectors:
    b       .                      @ reset (unused)
    b       vec_und
    b       vec_svc
    b       vec_pabt
    b       vec_dabt
    b       .
    b       vec_irq
    b       vec_fiq

vec_und:  mov r0, #1
          mov r1, lr
          b  klte_fault
vec_svc:  mov r0, #2
          mov r1, lr
          b  klte_fault
vec_pabt: mov r0, #3
          sub r1, lr, #4
          b  klte_fault
vec_dabt: mov r0, #4
          sub r1, lr, #8
          b  klte_fault
vec_irq:  mov r0, #5
          sub r1, lr, #4
          b  klte_fault
vec_fiq:  mov r0, #6
          sub r1, lr, #4
          b  klte_fault
