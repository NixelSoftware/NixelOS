[org 0x5000]
[bits 16]

%define VGA 0xB800
%define ATTR_NORMAL 0x07
%define ATTR_SELECT 0x70
%define ATTR_TITLE 0x0F
%define ATTR_ERROR 0x0C

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti

    mov ax, 0x0003
    int 0x10
    call draw_static
    call draw_options

key_loop:
    xor ah, ah
    int 0x16
    cmp ah, 0x48
    je .up
    cmp ah, 0x50
    je .down
    cmp ah, 0x1C
    je .enter
    jmp key_loop

.up:
    mov byte [selected], 0
    call draw_options
    jmp key_loop

.down:
    mov byte [selected], 1
    call draw_options
    jmp key_loop

.enter:
    cmp byte [selected], 0
    je boot_cd
    jmp boot_hdd

draw_static:
    mov ax, VGA
    mov es, ax
    xor di, di
    mov ax, 0x0720
    mov cx, 2000
    rep stosw

    mov di, (2 * 80 + 31) * 2
    mov si, title
    mov bl, ATTR_TITLE
    call puts_vram

    mov di, (4 * 80 + 20) * 2
    mov si, subtitle
    mov bl, ATTR_NORMAL
    call puts_vram
    ret

draw_options:
    mov ax, VGA
    mov es, ax
    mov di, (8 * 80) * 2
    mov ax, 0x0720
    mov cx, 4 * 80
    rep stosw

    cmp byte [selected], 0
    jne .opt1_normal
    mov si, opt1_sel
    mov bl, ATTR_SELECT
    jmp .draw1
.opt1_normal:
    mov si, opt1_norm
    mov bl, ATTR_NORMAL
.draw1:
    mov di, (8 * 80 + 28) * 2
    call puts_vram

    cmp byte [selected], 1
    jne .opt2_normal
    mov si, opt2_sel
    mov bl, ATTR_SELECT
    jmp .draw2
.opt2_normal:
    mov si, opt2_norm
    mov bl, ATTR_NORMAL
.draw2:
    mov di, (10 * 80 + 28) * 2
    call puts_vram
    ret

puts_vram:
    push ax
    push cx
    mov ah, bl
.loop:
    lodsb
    test al, al
    jz .done
    mov [es:di], ax
    add di, 2
    jmp .loop
.done:
    pop cx
    pop ax
    ret

show_error:
    mov ax, VGA
    mov es, ax
    mov di, (20 * 80 + 8) * 2
    mov bl, ATTR_ERROR
    call puts_vram

    xor ah, ah
    int 0x16

    mov di, (20 * 80) * 2
    mov ax, 0x0720
    mov cx, 80
    rep stosw
    call draw_options
    jmp key_loop

boot_hdd:
    xor ax, ax
    mov es, ax
    mov eax, 0
    mov cx, 1
    mov bx, 0x7C00
    mov dl, 0x80
    call read_units
    jnc .jump

    xor ax, ax
    mov es, ax
    mov ax, 0x0201
    mov cx, 0x0001
    mov dh, 0
    mov dl, 0x80
    mov bx, 0x7C00
    int 0x13
    jc .fail

.jump:
    mov dl, 0x80
    jmp 0x0000:0x7C00

.fail:
    mov si, err_hdd
    jmp show_error

boot_cd:
    mov byte [cd_drive], 0x80
.scan:
    mov dl, [cd_drive]
    call check_extensions
    jc .next

    mov word [unit], 2048
    mov dl, [cd_drive]
    mov eax, 17
    mov cx, 1
    mov bx, 0x8000
    call read_units
    jc .try_512
    call is_brvd
    jnc .found_2048

.try_512:
    mov word [unit], 512
    mov dl, [cd_drive]
    mov eax, 68
    mov cx, 4
    mov bx, 0x8000
    call read_units
    jc .next
    call is_brvd
    jnc .found_512

.next:
    inc byte [cd_drive]
    cmp byte [cd_drive], 0
    jne .scan
    jmp .not_found

.found_2048:
    mov word [unit], 2048
    jmp .found
.found_512:
    mov word [unit], 512

.found:
    mov eax, [0x8047]
    cmp word [unit], 2048
    je .cat_lba
    shl eax, 2
.cat_lba:
    mov cx, 1
    cmp word [unit], 2048
    je .cat_read
    mov cx, 4
.cat_read:
    mov dl, [cd_drive]
    mov bx, 0x8000
    call read_units
    jc .not_found

    cmp byte [0x8000], 1
    jne .not_found
    cmp word [0x801E], 0xAA55
    jne .not_found
    cmp byte [0x8020], 0x88
    jne .not_found
    cmp byte [0x8021], 0
    jne .not_found

    movzx ecx, word [0x8026]
    test ecx, ecx
    jz .not_found
    mov eax, [0x8028]
    cmp word [unit], 2048
    je .boot_lba
    shl eax, 2
.boot_lba:
    mov edx, ecx
    shl edx, 9
    cmp word [unit], 2048
    jne .units_512
    add edx, 2047
    shr edx, 11
    jmp .units
.units_512:
    mov edx, ecx
.units:
    cmp edx, 64
    ja .not_found
    mov cx, dx
    mov dl, [cd_drive]
    mov bx, 0x7C00
    call read_units
    jc .not_found

    mov dl, [cd_drive]
    jmp 0x0000:0x7C00

.not_found:
    mov si, err_cd
    jmp show_error

check_extensions:
    push ax
    push bx
    mov ah, 0x41
    mov bx, 0x55AA
    int 0x13
    jc .no
    cmp bx, 0xAA55
    jne .no
    pop bx
    pop ax
    clc
    ret
.no:
    pop bx
    pop ax
    stc
    ret

is_brvd:
    push si
    push di
    push cx
    mov si, 0x8001
    mov di, cd001
    mov cx, 5
    call memcmp
    jc .no
    mov si, 0x8007
    mov di, eltorito
    mov cx, 9
    call memcmp
    jc .no
    clc
    jmp .done
.no:
    stc
.done:
    pop cx
    pop di
    pop si
    ret

memcmp:
    push ax
    push si
    push di
    push cx
.loop:
    test cx, cx
    jz .equal
    mov al, [si]
    cmp al, [di]
    jne .diff
    inc si
    inc di
    dec cx
    jmp .loop
.equal:
    clc
    jmp .done
.diff:
    stc
.done:
    pop cx
    pop di
    pop si
    pop ax
    ret

read_units:
    mov [dap_count], cx
    mov [dap_off], bx
    mov word [dap_seg], 0
    mov [dap_lba], eax
    mov dword [dap_lba + 4], 0
    mov si, dap
    mov ah, 0x42
    int 0x13
    ret

selected db 0
unit dw 2048
cd_drive db 0x80

dap:
    db 0x10, 0
dap_count: dw 0
dap_off:   dw 0
dap_seg:   dw 0
dap_lba:   dq 0

title db "NixelOS Boot Disk", 0
subtitle db "Use arrow keys to choose, Enter to boot", 0
opt1_sel db "> Boot From CD-ROM", 0
opt1_norm db "  Boot From CD-ROM", 0
opt2_sel db "> Boot From Hard Disk", 0
opt2_norm db "  Boot From Hard Disk", 0
err_cd db "No bootable CD-ROM found. Press any key.", 0
err_hdd db "No bootable hard disk found. Press any key.", 0
cd001 db "CD001"
eltorito db "EL TORITO"
