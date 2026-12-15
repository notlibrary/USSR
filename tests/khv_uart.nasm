; Flat 32-bit guest. Verify divisor writes stay separate from serial output.
bits 32
        mov dx, 0x3fb
        mov al, 0x83
        out dx, al
        mov dx, 0x3f8
        mov al, 'X'
        out dx, al
        in al, dx
        cmp al, 'X'
        jne fail
        inc dx
        mov al, 1
        out dx, al
        in al, dx
        cmp al, 1
        jne fail
        mov dx, 0x3fb
        mov al, 3
        out dx, al
        mov dx, 0x3f9
        in al, dx
        test al, al
        jnz fail
        mov al, 2
        out dx, al
        mov dx, 0x3fa
        in al, dx
        cmp al, 2
        jne fail
        in al, dx
        cmp al, 1
        jne fail
        mov al, 7
        out dx, al
        in al, dx
        cmp al, 0xc1
        jne fail
        mov dx, 0x3ff
        mov al, 0x5a
        out dx, al
        in al, dx
        cmp al, 0x5a
        jne fail
        mov dx, 0x3fd
        in al, dx
        cmp al, 0x60
        jne fail
        mov al, 'P'
        jmp done
fail:   mov al, 'F'
done:   mov dx, 0x3f8
        out dx, al
        hlt
