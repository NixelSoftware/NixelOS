[org 0x7C00]
[bits 16]

%ifndef FLOPPY_STAGE2_SECTORS
%define FLOPPY_STAGE2_SECTORS 8
%endif

    jmp short start
    nop
    db "NIXELOS "
    dw 512
    db 1
    dw 1 + FLOPPY_STAGE2_SECTORS
    db 2
    dw 224
    dw 2880
    db 0xF0
    dw 9
    dw 18
    dw 2
    dd 0
    dd 0
    db 0
    db 0
    db 0x29
    dd 0x4E49584F
    db "NIXELBOOT  "
    db "FAT12   "

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti

    mov [boot_drive], dl
    mov ax, 0x0200 | FLOPPY_STAGE2_SECTORS
    mov cx, 0x0002
    mov dh, 0
    mov dl, [boot_drive]
    mov bx, 0x5000
    int 0x13
    jc .error

    mov dl, [boot_drive]
    jmp 0x0000:0x5000

.error:
    mov si, msg_error
    call puts
.hang:
    cli
    hlt
    jmp .hang

puts:
    pusha
    mov ah, 0x0E
.loop:
    lodsb
    test al, al
    jz .done
    int 0x10
    jmp .loop
.done:
    popa
    ret

msg_error db "Boot error", 13, 10, 0
boot_drive db 0

times 510 - ($ - $$) db 0
dw 0xAA55
