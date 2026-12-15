; KHV 32-bit flat guest. Expect 'P' on the serial console, 'F' on failure.
bits 32
        mov dx, 0xcf8
        in eax, dx
        test eax, eax
        jnz fail
        mov dx, 0xcfc
        in eax, dx
        cmp eax, -1
        jne fail

        mov dx, 0xcf8
        mov eax, 0x80000008
        out dx, eax
        mov dx, 0xcfe
        in ax, dx
        cmp eax, 0x80000600
        jne fail

        mov dx, 0xcf8
        mov eax, 0x8000080b
        out dx, eax
        in eax, dx
        cmp eax, 0x80000808
        jne fail
        mov dx, 0xcfc
        in eax, dx
        cmp eax, 0x01010000
        jne fail
        mov dx, 0xcff
        mov eax, 0xabcdef00
        in al, dx
        cmp eax, 0xabcdef01
        jne fail

        mov dx, 0xcf8
        mov eax, 0x80000810
        out dx, eax
        mov dx, 0xcfc
        mov eax, -1
        out dx, eax
        in eax, dx
        test eax, eax
        jnz fail

        mov dx, 0xcf8
        mov eax, 0x80000804
        out dx, eax
        mov dx, 0xcfc
        xor eax, eax
        out dx, ax
        mov dx, 0x1f7
        in al, dx
        cmp al, 0xff
        jne fail
        mov dx, 0xcfc
        out dx, al
        in eax, dx
        cmp eax, 1
        jne fail

        mov dx, 0xcf8
        mov eax, 0x800108fc
        out dx, eax
        mov dx, 0xcfe
        xor eax, eax
        out dx, ax
        in ax, dx
        cmp eax, 0xffff
        jne fail
        mov al, 'P'
        jmp done
fail:   mov al, 'F'
done:   mov dx, 0x3f8
        out dx, al
        hlt
