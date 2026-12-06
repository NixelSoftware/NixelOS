[org 0x7C00]
[bits 16]

entry:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    jmp 0x0000:0x7E00

times 446 - ($ - $$) db 0
times 64 db 0
dw 0xAA55
