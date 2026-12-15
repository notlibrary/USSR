; Reset ROM. Program PIC IRQ0 and PIT, then wait twice for IRQ0.
bits 16
org 0
start:
        cli
        xor ax, ax
        mov ss, ax
        mov ds, ax
        mov sp, 0x7c00
        mov word [8*4], irq0
        mov word [8*4+2], cs
        mov al, 0x13
        out 0x20, al
        mov al, 8
        out 0x21, al
        mov al, 1
        out 0x21, al
        mov al, 0xfe
        out 0x21, al
        mov al, 0x34
        out 0x43, al
        xor al, al
        out 0x40, al
        out 0x40, al
        mov cx, 2
.wait:
        sti
        hlt
        cli
        loop .wait
        cmp byte [0x500], 2
        jne fail
        mov al, 'P'
        jmp done
fail:   mov al, 'F'
done:   out 0xe9, al
        hlt
irq0:
        push ax
        inc byte [0x500]
        mov al, 0x20
        out 0x20, al
        pop ax
        iret
times 0xfff0-($-$$) db 0
        jmp 0xf000:start
times 65536-($-$$) db 0
