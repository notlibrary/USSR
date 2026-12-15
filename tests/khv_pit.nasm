; 32-bit flat guest. Check channel programming and both latch commands.
bits 32
        mov al, 0x34
        out 0x43, al
        mov al, 1
        out 0x40, al
        xor al, al
        out 0x40, al
        out 0x43, al
        in al, 0x40
        cmp al, 1
        jne fail
        in al, 0x40
        test al, al
        jnz fail

        mov al, 0xb0
        out 0x43, al
        mov al, 3
        out 0x42, al
        xor al, al
        out 0x42, al
        mov al, 0xd2
        out 0x43, al
        in al, 0x40
        cmp al, 1
        jne fail
        in al, 0x40
        test al, al
        jnz fail
        mov al, 'P'
        jmp done
fail:   mov al, 'F'
done:   out 0xe9, al
        hlt
