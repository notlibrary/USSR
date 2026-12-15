; 32-bit flat guest. Reproduce the interleaved SeaBIOS 8259 setup.
bits 32
        mov al, 0x11
        out 0x20, al
        out 0xa0, al
        mov al, 8
        out 0x21, al
        mov al, 0x70
        out 0xa1, al
        mov al, 4
        out 0x21, al
        mov al, 2
        out 0xa1, al
        mov al, 1
        out 0x21, al
        out 0xa1, al
        in al, 0x21
        test al, al
        jnz fail
        mov al, 0xfb
        out 0x21, al
        mov al, 0xff
        out 0xa1, al
        mov al, 0x0b
        out 0xa0, al
        in al, 0xa0
        test al, al
        jnz fail
        mov al, 0x0a
        out 0x20, al
        in al, 0x20
        test al, al
        jnz fail
        mov al, 0x63
        out 0xa0, al
        mov al, 0x20
        out 0x20, al
        in al, 0x21
        cmp al, 0xfb
        jne fail
        in al, 0xa1
        cmp al, 0xff
        jne fail

        ; Reinitialize only the primary in single mode without ICW4.
        mov al, 0x12
        out 0x20, al
        mov al, 0x28
        out 0x21, al
        mov al, 0x55
        out 0x21, al
        in al, 0x21
        cmp al, 0x55
        jne fail
        in al, 0xa1
        cmp al, 0xff
        jne fail
        mov al, 'P'
        jmp done
fail:   mov al, 'F'
done:   out 0xe9, al
        hlt
