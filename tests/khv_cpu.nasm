; 64 KiB reset ROM. Exercise SeaBIOS's EFLAGS.ID probe and CPU leaves.
bits 16
org 0
start:
        cli
        xor ax, ax
        mov ss, ax
        mov sp, 0x7c00
        ; Firmware is free to clear the former bootstrap paging area.
        mov ax, 0x2000
        mov es, ax
        xor ax, ax
        xor di, di
        mov cx, 0x2800
        cld
        rep stosw
        mov [0x1000], ax
        ; Install a real-mode handler and verify return IP, flags and SP.
        mov ds, ax
        mov word [0x60*4], handler
        mov word [0x60*4+2], cs
        stc
        int 0x60
        jnc fail
        cmp ax, 0x1234
        jne fail
        cmp sp, 0x7c00
        jne fail
        ; Check both guest descriptor tables after the interrupt return.
        sidt [0x500]
        cmp word [0x500], 0x3ff
        jne fail
        cmp dword [0x502], 0
        jne fail
        mov word [0x500], 0x17
        mov dword [0x502], 0x600
        lgdt [0x500]
        sgdt [0x510]
        cmp word [0x510], 0x17
        jne fail
        cmp dword [0x512], 0x600
        jne fail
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
        cmp ebx, 'Auth'
        jne fail
        cmp edx, 'enti'
        jne fail
        cmp ecx, 'cAMD'
        jne fail
        cpuid
        cmp eax, 0x600
        jne fail
        test ebx, ebx
        jnz fail
        test ecx, ~((1 << 0) | (1 << 9) | (1 << 13) | (1 << 19) | (1 << 20) | (1 << 23))
        jnz fail
        and edx, ~(1 << 23)
        cmp edx, 0x07008161
        jne fail
        mov eax, 0x80000000
        cpuid
        cmp eax, 0x80000001
        jne fail
        cpuid
        test ecx, ~1
        jnz fail
        cmp edx, 1 << 29
        jne fail
        mov eax, 0x80000002
        cpuid
        or eax, ebx
        or eax, ecx
        or eax, edx
        jnz fail
        xor al, al
        out 0xf0, al
        out 0xf1, al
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
handler:
        mov ax, 0x1234
        clc
        iret
times 0xfff0-($-$$) db 0
        jmp 0xf000:start
times 65536-($-$$) db 0
