; 32-bit flat guest. Check both 8237 controllers and SeaBIOS cascade setup.
bits 32
        xor eax, eax
        out 0x0e, al
        out 0xdc, al
        out 0x0d, al
        in al, 0xde
        test al, al
        jnz fail
        xor al, al
        out 0xda, al
        mov al, 0xc0
        out 0xd6, al
        xor al, al
        out 0xd4, al
        in al, 0xde
        cmp al, 0x0e
        jne fail
        in al, 0x0f
        cmp al, 0x0f
        jne fail
        mov al, 4
        out 0xd4, al
        in al, 0xde
        cmp al, 0x0f
        jne fail
        mov al, 0xfa
        out 0x0f, al
        mov al, 3
        out 0x0a, al
        in al, 0x0f
        cmp al, 2
        jne fail
        in al, 0x08
        test al, al
        jnz fail
        in al, 0xd0
        test al, al
        jnz fail
        mov al, 'P'
        jmp done
fail:   mov al, 'F'
done:   out 0xe9, al
        hlt
