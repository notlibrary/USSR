; 64 KiB reset ROM. Exercise SeaBIOS's EFLAGS.ID probe and CPU leaves.
bits 16
org 0
start:
        cli
        xor ax, ax
        mov ss, ax
        mov sp, 0x7c00
        pushfd
        pop ecx
        mov edx, ecx
        xor edx, 1 << 21
        push edx
        popfd
        pushfd
        pop eax
        push ecx
        popfd
        xor eax, ecx
        test eax, 1 << 21
        jz fail
        xor eax, eax
        cpuid
        cmp eax, 1
        jne fail
        cmp ebx, 'KHV '
        jne fail
        cmp edx, 'Virt'
        jne fail
        cmp ecx, 'ual '
        jne fail
        cpuid
        cmp eax, 0x600
        jne fail
        or ebx, ecx
        or ebx, edx
        jnz fail
        mov eax, 0x80000000
        cpuid
        or eax, ebx
        or eax, ecx
        or eax, edx
        jnz fail
        mov dx, 0x510
        xor ax, ax
        out dx, ax
        inc dx
        in al, dx
        cmp al, 0xff
        jne fail
        mov al, 'P'
        jmp done
fail:   mov al, 'F'
done:   out 0xe9, al
        hlt
times 0xfff0-($-$$) db 0
        jmp 0xf000:start
times 65536-($-$$) db 0
