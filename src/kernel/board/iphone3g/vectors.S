.syntax unified
.arm

.section .text.vectors, "ax"
.align 5
.global _vectors

_vectors:
    b   _vec0
    b   _vec1
    b   _vec2
    b   _vec3
    b   _vec4
    b   _vec5
    b   _vec6
    b   _vec7

_vec0:
    mov r0, #0
    mov r1, #0
    b   _vec_common
_vec1:
    mov r0, #1
    mov r1, lr
    b   _vec_common
_vec2:
    mov r0, #2
    mov r1, lr
    b   _vec_common
_vec3:
    mov r0, #3
    mov r1, lr
    b   _vec_common
_vec4:
    mov r0, #4
    mov r1, lr
    b   _vec_common
_vec5:
    mov r0, #5
    mov r1, lr
    b   _vec_common
_vec6:
    mov r0, #6
    mov r1, lr
    b   _vec_common
_vec7:
    mov r0, #7
    mov r1, lr
    b   _vec_common

_vec_common:
    bl  arm_exception
1:  wfi
    b   1b

.section .note.GNU-stack, "", %progbits
