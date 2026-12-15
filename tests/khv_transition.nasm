; Reset-vector guest following the Linux 32-bit decompressor's handoff.
bits 16
org 0
        cli
        lgdt [cs:gdtr]
        mov eax, cr0
        or al, 1
        mov cr0, eax
        jmp dword 8:0xf0000+protected
align 8
gdt:    dq 0, 0x00cf9a000000ffff, 0x00af9a000000ffff, 0x00cf92000000ffff
gdtr:   dw $-gdt-1
        dd 0xf0000+gdt
bits 32
protected:
        mov ax, 24
        mov ds, ax
        mov ss, ax
        mov esp, 0x8000
        mov eax, cr4
        or eax, 0x620
        mov cr4, eax
        mov dword [0x1000], 0x2003
        mov dword [0x2000], 0x3003
        mov dword [0x3000], 0x83
        mov dword [0x2018], 0x4003  ; APIC linear mapping in the fourth GiB
        mov dword [0x4fb0], 0xfec00083
        mov dword [0x4fb8], 0xfee00083
        mov dword [0x3008], 0x83     ; alias low memory at 2 MiB
%ifdef BAD_CR3
        mov ebx, 0x20000000           ; outside even a 512 MiB guest
%else
        mov ebx, 0x1000
%endif
        mov cr3, ebx
        mov edx, cr3
        cmp edx, ebx
        jne failed
        mov ecx, 0xc0000080
        rdmsr
        test eax, eax
        jnz failed
%ifdef BAD_EFER
        bts eax, 12                   ; guest may not set SVME
%else
        bts eax, 8
%endif
        wrmsr
        push 16
        push dword 0x2f0000+long_entry
        mov eax, 0x80050033
        mov cr0, eax
        retf
failed:
        mov al, 'F'
        out 0xe9, al
        hlt
bits 64
long_entry:
        mov rax, cr4
        and eax, 0x20
        mov cr4, rax
        or eax, 0x690
        mov cr4, rax
        rdmsr
        cmp eax, 0x500
        jne failed
        or eax, 1
        wrmsr
        rdmsr
        cmp eax, 0x501
        jne failed
        mov eax, 0x80050033
        db 0x0f, 0x22, 0xc0
        mov r8, 0x123456789abcdef0
        movq xmm15, r8
        xor eax, eax
        cpuid
        movq r9, xmm15
        cmp r9, r8
        jne failed
        mov ecx, 0xc0000101
        mov dword [0x5100], 0x31415926
        mov eax, 0x5100
        xor edx, edx
        wrmsr
        rdmsr
        cmp eax, 0x5100
        jne failed
        test edx, edx
        jnz failed
        cmp dword [gs:0], 0x31415926
        jne failed
        mov ecx, 0xc0000100
        mov eax, 0x5100
        xor edx, edx
        wrmsr
        cmp dword [fs:0], 0x31415926
        jne failed
        rdtsc
        shl rdx, 32
        or rax, rdx
        mov r10, rax
        rdtsc
        shl rdx, 32
        or rax, rdx
        cmp rax, r10
        jb failed
        mov ecx, 0x1b
        rdmsr
        cmp eax, 0xfee00900
        jne failed
        test edx, edx
        jnz failed
        mov edi, 0xfee00000
        mov eax, [dword rdi+0x20]
        test eax, eax
        jnz failed
        mov eax, [dword rdi+0x30]
        cmp eax, 0x00050014
        jne failed
        mov eax, 0xfec00000
        mov ebx, 1
        mov [rax], ebx
        mov eax, [rax+0x10]
        cmp eax, 0x00170011
        jne failed
        mov eax, 0xfec00000
        mov edx, 0x10
        mov [rax], edx
        mov r12d, [rax+0x10]
        cmp r12d, 0x10000
        jne failed
        mov r12d, 0x10031
        mov [rax+0x10], r12d
        mov eax, [rax+0x10]
        cmp eax, 0x10031
        jne failed
        mov ecx, 0xc0000081
        xor eax, eax
        mov edx, 16                 ; SYSCALL loads CS=16 and SS=24
        wrmsr
        rdmsr
        cmp edx, 16
        jne failed
        test eax, eax
        jnz failed
        mov ecx, 0xc0000082
        lea rax, [rel syscall_entry]
        mov rdx, rax
        shr rdx, 32
        wrmsr
        mov ecx, 0xc0000084
        xor eax, eax
        xor edx, edx
        wrmsr
        mov ecx, 0x174
        mov eax, 16
        xor edx, edx
        wrmsr
        rdmsr
        cmp eax, 16
        jne failed
        test edx, edx
        jnz failed
        syscall
        cmp eax, 0x1234
        jne failed
        ; A guarded probe of an absent MSR must arrive at the guest IDT.
        lea rax, [rel gp_handler]
        mov word [0x60d0], ax
        mov word [0x60d2], 16
        mov word [0x60d4], 0x8e00
        shr rax, 16
        mov word [0x60d6], ax
        shr rax, 16
        mov dword [0x60d8], eax
        mov dword [0x60dc], 0
        lidt [rel idtr]
        xor r11d, r11d
        mov ecx, 0x201e
        rdmsr
        cmp r11d, 1
        jne failed
        mov dx, 0x3d4
        mov ax, 0x420f
        out dx, ax
        inc dx
        xor eax, eax
        in al, dx
        cmp al, 0x42
        jne failed
        mov dx, 0xcf8
        mov eax, 0x80000000
        out dx, eax
        mov dx, 0xcfb
        mov al, 1
        out dx, al
        mov dx, 0xcf8
        in eax, dx
        cmp eax, 0x80000000
        jne failed
        mov dx, 0xcfc
        in eax, dx
        cmp eax, 0x00011234
        jne failed
        in al, 0x87
        cmp al, 0xff
        jne failed
        mov al, 0xd3
        out 0x64, al
        mov al, 0x56
        out 0x60, al
        in al, 0x64
        and al, 0x21
        cmp al, 0x21
        jne failed
        in al, 0x60
        cmp al, 0x56
        jne failed
        in al, 0x64
        test al, 0x21
        jnz failed
        lea rax, [rel timer_handler]
        mov word [0x6200], ax
        mov word [0x6202], 16
        mov word [0x6204], 0x8e00
        shr rax, 16
        mov word [0x6206], ax
        shr rax, 16
        mov dword [0x6208], eax
        mov dword [0x620c], 0
        mov al, 0x13
        out 0x20, al
        mov al, 0x20
        out 0x21, al
        mov al, 3
        out 0x21, al
        mov al, 0xfe
        out 0x21, al
        mov al, 0x34
        out 0x43, al
        xor al, al
        out 0x40, al
        out 0x40, al
        xor r11d, r11d
        sti
        hlt
        cli
        test r11d, r11d
        jz failed
        mov al, 'P'
        out 0xe9, al
        hlt
gp_handler:
        cmp qword [rsp], 0
        jne failed
        add rsp, 8
        add qword [rsp], 2
        mov r11d, 1
        iretq
timer_handler:
        inc r11d
        iretq
idtr:   dw 0x20f
        dq 0x6000
syscall_entry:
        mov eax, 0x1234
        jmp rcx
times 0xfff0-($-$$) db 0
bits 16
        jmp 0xf000:0
times 65536-($-$$) db 0
