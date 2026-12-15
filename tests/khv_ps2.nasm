; Flat 32-bit guest. Probe controller status and the keyboard reply queue.
bits 32
        mov al, 0xaa
        out 0x64, al
        in al, 0x64
        and al, 7
        cmp al, 5
        jne fail
        in al, 0x60
        cmp al, 0x55
        jne fail
        mov al, 0x60
        out 0x64, al
        mov al, 0x47
        out 0x60, al
        mov al, 0xad
        out 0x64, al
        mov al, 0x20
        out 0x64, al
        in al, 0x60
        cmp al, 0x57
        jne fail
        mov al, 0xae
        out 0x64, al
        mov al, 0xff
        out 0x60, al
        in al, 0x60
        cmp al, 0xfa
        jne fail
        in al, 0x64
        test al, 1
        jz fail
        in al, 0x60
        cmp al, 0xaa
        jne fail
        in al, 0x64
        test al, 1
        jnz fail
        mov al, 0xd4
        out 0x64, al
        mov al, 0xff
        out 0x60, al
        in al, 0x64
        and al, 0x21
        cmp al, 0x21
        jne fail
        in al, 0x60
        cmp al, 0xfe
        jne fail
        in al, 0x64
        test al, 0x21
        jnz fail
        mov al, 'P'
        jmp done
fail:   mov al, 'F'
done:   out 0xe9, al
        hlt
