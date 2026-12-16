; KHV: kernel-only AMD SVM backend. Single physical CPU, one ASID reused
; with a full flush on entry. No host device or host page is passed through.
; AMD APM vol. 2, SVM and Appendix B (VMCB layout).
; Shadow the guest paging setup until CR0.PG commits the switch.
KHV_CR3     equ 0x13548
KHV_CR4     equ 0x13550
KHV_LME     equ 0x13558
KHV_CRTC_INDEX equ 0x13559
KHV_IOAPIC_SEL equ 0x13900
KHV_IOAPIC_ID equ 0x13904
KHV_IOAPIC_REDIRECT equ 0x13908
KHV_CRTC_CURSOR equ 0x1355a
KHV_HOST_FX equ 0x17000
KHV_GUEST_FX equ 0x17200
KHV_RESET_PT equ 0x16000
KHV_RESET_GPA equ 0x20000000          ; beyond the maximum guest RAM
KHV_RESET_PAGES equ 130              ; directory, 128 low PTs, high PT
KHV_RAM     equ 0x118000
KHV_LARGE_NEXT equ 0x13538
KHV_LARGE_SIZE equ 0x13540
KHV_REGS    equ 0x13000
KHV_OUTPUT  equ 0x13100
KHV_LENGTH  equ 0x13080
KHV_INPUT   equ 0x13088
KHV_CMOS_INDEX equ 0x13089
KHV_FIRMWARE equ 0x1308a
KHV_PCI_ADDR equ 0x1308c
; Each 8237 has a channel mask followed by four mode bytes.
KHV_DMA1    equ 0x13090
KHV_DMA2    equ 0x13098
; Two guest-local 8259s. Offset 0 is the mask, 1..4 hold ICW1..4.
KHV_PIC1    equ 0x130a0
KHV_PIC2    equ 0x130a8
KHV_PIC_STEP equ 5                  ; next ICW number, zero when ready
KHV_PIT     equ 0x130b0              ; three 24-byte channel records
PIT_ACCESS  equ 0
PIT_PHASE   equ 1
PIT_LATCHED equ 2
PIT_RELOAD  equ 4
PIT_PENDING equ 6
PIT_EPOCH   equ 8
PIT_SNAPSHOT equ 16
PIT_READ_PHASE equ 18
KHV_PCI_HOST equ 0x13700
KHV_PCI_IDE  equ 0x13800
KHV_PS2     equ 0x13500
PS2_CONFIG  equ 0
PS2_PENDING equ 1
PS2_PARAM   equ 2
PS2_COUNT   equ 3                    ; low two bits count, bit 5 auxiliary
PS2_BYTES   equ 4
KHV_RAM_SIZE equ 0x13508
KHV_UART    equ 0x13510              ; COM1 register storage
KHV_TIMER_LAST equ 0x13520
KHV_TIMER_MODE equ 0x13528
KHV_TIMER_ON equ 0x13529
KHV_HALTED equ 0x1352a
PIC_ISR equ 6
PIC_READ_ISR equ 7
KHV_ATAPI_BATCH equ 512              ; words per worker slice
KHV_STRING_BASE equ 0x13530
KHV_CMOS    equ 0x13600
KHV_HSAVE   equ 0x1000
KHV_HOST    equ 0x2000
KHV_IOPM    equ 0x3000
KHV_MSRPM   equ 0x6000
KHV_NPT     equ 0x8000
KHV_PDPT    equ 0x9000
KHV_PD      equ 0xa000
KHV_PT      equ 0x18000
KHV_EFER    equ 0xc0000080
KHV_HSAVE_PA equ 0xc0010117

align 8
khv_slots: times 4 dq 0
khv_active: dq 0
khv_large_free: dq 0
; ModRM register number to KHV_REGS index. EAX and ESP use the VMCB.
khv_cr_gpr: db 0,1,2,0,0,5,3,4

; x86-64-v2 additions use integer registers or existing FXSAVE state.
KHV_V2_ECX equ (1 << 0) | (1 << 9) | (1 << 13) | (1 << 19) | (1 << 20) | (1 << 23)
khv_basic_ecx: dd 0
khv_basic_edx: dd 0
khv_extended_ecx: dd 0
khv_ready: db 0
; Lowercase letters ordered by ASCII. Input is a make/break pair.
khv_keys_set1: db 0x1e,0x30,0x2e,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32
               db 0x31,0x18,0x19,0x10,0x13,0x1f,0x14,0x16,0x2f,0x11,0x2d,0x15,0x2c
khv_keys_set2: db 0x1c,0x32,0x21,0x23,0x24,0x2b,0x34,0x33,0x43,0x3b,0x42,0x4b,0x3a
               db 0x31,0x44,0x4d,0x15,0x2d,0x1b,0x2c,0x3c,0x2a,0x1d,0x22,0x35,0x1a
khv_digits_set1: db 0x0b,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a
khv_digits_set2: db 0x45,0x16,0x1e,0x26,0x25,0x2e,0x36,0x3d,0x3e,0x46
n_k_khv: db "k_khv",0

; k_khv(result): op slot [arguments]. No program may call this primitive
; directly, including programs launched by an administrator.
bi_k_khv:
        mov rax, -1
        cmp r13, [kernel_program]
        jne bi_int_out
        cmp esi, 2
        jb bi_int_out
        cmp qword [rdi], T_INT
        jne bi_int_out
        cmp qword [rdi+16], T_INT
        jne bi_int_out
        mov r8, [rdi+24]
        cmp r8, 4
        jae bi_int_out
        push rbx
        push rdx
        mov rbx, [khv_slots+r8*8]
        mov rcx, [rdi+8]
        test rcx, rcx
        jz .probe
        cmp byte [khv_ready], 1
        jne .out
        cmp rcx, 1
        je .create
        test rbx, rbx
        jz .out
        add rbx, 4095
        and rbx, -4096
        cmp rcx, 2
        je .step
        cmp rcx, 3
        je .stop
        cmp rcx, 4
        je .screen
        cmp rcx, 6
        je .port_value
        cmp rcx, 8
        je .sector_reply
        cmp rcx, 7
        je .port_reply
        cmp rcx, 9
        je .vga_screen
        cmp rcx, 10
        je .vga_key
        cmp rcx, 5
        jne .out
        cmp esi, 3
        jne .out
        cmp qword [rdi+32], T_INT
        jne .out
        cmp byte [rbx+KHV_INPUT], 0
        jne .out
        mov al, [rdi+40]
        mov [rbx+KHV_INPUT], al
        xor eax, eax
.out:
        pop rdx
        pop rbx
        jmp bi_int_out
.port_value:
        test byte [rbx+0x78], 4
        jz .scalar_value
        mov ecx, [rbx+KHV_REGS+24]     ; DS:ESI, checked at .string_io
        add rcx, [rbx+KHV_STRING_BASE]
        movzx eax, word [rbx+KHV_RAM+rcx]
        jmp .out
.scalar_value:
        test byte [rbx+0x78], 0x20
        jnz .scalar_word
        movzx eax, byte [rbx+0x5f8]
        jmp .out
.scalar_word:
        movzx eax, word [rbx+0x5f8]
        jmp .out
.sector_reply:
        ; Fast path for a full forward REP INSW batch. Device state stays
        ; in Moscow. Fall back to individual words for short/reverse I/O.
        cmp esi, 4
        jne .out
        cmp qword [rdi+32], T_VEC
        jne .out
        cmp qword [rdi+48], T_INT
        jne .out
        mov ecx, [rbx+0x78]
        and ecx, 0xffff007d
        cmp ecx, 0x01f0002d
        jne .out
        test word [rbx+0x570], 0x400
        jnz .out
        mov ecx, [rbx+KHV_REGS+8]
        test ecx, ecx
        jz .out
        test ecx, KHV_ATAPI_BATCH-1
        jnz .out
        mov rsi, [rdi+40]
        mov rcx, [rsi+VEC_COUNT]
        sub rcx, KHV_ATAPI_BATCH*2
        jb .out
        mov rdx, [rdi+56]
        cmp rdx, rcx
        ja .out
        shl rdx, 4
        add rdx, [rsi+VEC_ITEMS]
        mov edi, [rbx+KHV_REGS+32]
        add rdi, [rbx+KHV_STRING_BASE]
        lea rcx, [rdi+KHV_ATAPI_BATCH*2]
        cmp rcx, [rbx+KHV_RAM_SIZE]
        ja .out
        lea rdi, [rbx+KHV_RAM+rdi]
        mov ecx, KHV_ATAPI_BATCH*2
.sector_copy:
        mov al, [rdx+8]
        stosb
        add rdx, 16
        loop .sector_copy
        add dword [rbx+KHV_REGS+32], KHV_ATAPI_BATCH*2
        sub dword [rbx+KHV_REGS+8], KHV_ATAPI_BATCH
        jz .string_done
        jmp .reply_done
.port_reply:
        cmp esi, 3
        jne .out
        cmp qword [rdi+32], T_INT
        jne .out
        mov rdx, [rbx+0x78]
        mov eax, [rdi+40]
        test dl, 4
        jnz .string_reply
        test dl, 0x20
        jnz .reply_word
        mov [rbx+0x5f8], al
        jmp .reply_done
.reply_word:
        mov [rbx+0x5f8], ax
.reply_done:
        xor eax, eax
        jmp .out
.string_reply:
        ; Commit exactly one word after the device has serviced it.
        lea rsi, [rbx+KHV_REGS+24]
        test dl, 1
        jz .string_advance
        add rsi, 8
        mov ecx, [rsi]
        add rcx, [rbx+KHV_STRING_BASE]
        mov [rbx+KHV_RAM+rcx], ax
.string_advance:
        mov ecx, 2
        test word [rbx+0x570], 0x400   ; DF
        jz .string_move
        neg ecx
.string_move:
        add [rsi], ecx
        dec dword [rbx+KHV_REGS+8]     ; ECX
        jz .string_done
        ; Resume REP at the same RIP after each bounded batch.
        test dword [rbx+KHV_REGS+8], KHV_ATAPI_BATCH-1
        jz .reply_done
        mov eax, 1
        jmp .out
.string_done:
        mov rax, [rbx+0x80]
        mov [rbx+0x578], rax
        jmp .reply_done
.vga_key:
        cmp esi, 3
        jne .out
        cmp qword [rdi+32], T_INT
        jne .out
        cmp byte [rbx+KHV_FIRMWARE], 1
        jne .out
        lea rsi, [rbx+KHV_PS2]
        cmp byte [rsi+PS2_COUNT], 0
        jne .out
        mov rcx, [rdi+40]
        lea rdx, [rcx-'a']
        cmp rdx, 25
        jbe .vga_letter
        lea rdx, [rcx-'0']
        cmp rdx, 9
        jbe .vga_digit
        cmp rcx, 32
        je .vga_space
        cmp rcx, 13
        je .vga_enter
        cmp rcx, 8
        jne .out
        mov edx, 0x660e
        jmp .vga_enqueue
.vga_enter:
        mov edx, 0x5a1c
        jmp .vga_enqueue
.vga_space:
        mov edx, 0x2939
        jmp .vga_enqueue
.vga_digit:
        movzx ecx, byte [khv_digits_set2+rdx]
        shl ecx, 8
        movzx edx, byte [khv_digits_set1+rdx]
        jmp .vga_codes
.vga_letter:
        movzx ecx, byte [khv_keys_set2+rdx]
        shl ecx, 8
        movzx edx, byte [khv_keys_set1+rdx]
.vga_codes:
        or edx, ecx
.vga_enqueue:
        test byte [rsi+PS2_CONFIG], 0x40
        jz .vga_untranslated
        movzx edx, dl
        mov dh, dl
        or dh, 0x80
        mov byte [rsi+PS2_COUNT], 2
        jmp .vga_write
.vga_untranslated:
        movzx edx, dh
        imul edx, 0x10001
        or edx, 0xf000
        mov byte [rsi+PS2_COUNT], 3
.vga_write:
        mov [rsi+PS2_BYTES], edx
        xor eax, eax
        jmp .out
.vga_screen:
        ; All supported guests have at least 1 MiB of private RAM.
        sub rsp, 2032
        mov rdi, rsp
        lea rsi, [rbx+KHV_RAM+0xb8000]
        mov edx, 25
.vga_row:
        mov ecx, 80
.vga_cell:
        lodsw
        cmp al, 32
        jb .vga_blank
        cmp al, 126
        jbe .vga_character
.vga_blank:
        mov al, ' '
.vga_character:
        stosb
        loop .vga_cell
        mov al, 10
        stosb
        dec edx
        jnz .vga_row
        mov rsi, rsp
        mov ecx, 2025
        call new_string
        add rsp, 2032
        pop rdx
        pop rbx
        jmp bi_str_out
.screen:
        lea rsi, [rbx+KHV_OUTPUT]
        mov ecx, [rbx+KHV_LENGTH]
        call new_string
        pop rdx
        pop rbx
        jmp bi_str_out
.stop:
        xor esi, esi
        xchg rsi, [khv_slots+r8*8]
        mov rax, [rbx+KHV_LARGE_SIZE]
        test rax, rax
        jz .stop_small
        lea rcx, [rbx+rax]
        cmp rbx, [pmm_end]
        jne .cache_large
        mov [pmm_end], rcx
        shr rax, 12
        add [pmm_free_n], rax
        ; An earlier stop may have left a reusable range just above us.
.reclaim_large:
        lea rdi, [khv_large_free]
.reclaim_search:
        mov rsi, [rdi]
        test rsi, rsi
        jz .stop_done
        cmp rsi, [pmm_end]
        je .reclaim_found
        lea rdi, [rsi+KHV_LARGE_NEXT]
        jmp .reclaim_search
.reclaim_found:
        mov rax, [rsi+KHV_LARGE_NEXT]
        mov [rdi], rax
        mov rax, [rsi+KHV_LARGE_SIZE]
        add [pmm_end], rax
        shr rax, 12
        add [pmm_free_n], rax
        jmp .reclaim_large
.cache_large:
        mov rax, [khv_large_free]
        mov [rbx+KHV_LARGE_NEXT], rax
        mov [khv_large_free], rbx
        jmp .stop_done
.stop_small:
        mov rdi, [kpool]
        call pool_free
.stop_done:
        xor eax, eax
        jmp .out
.probe:
        mov eax, 1
        cpuid
        bt ecx, 31
        jc .virtual
        mov eax, 0x40000000
        cpuid
        sub eax, 0x40000000
        cmp eax, 0xffff
        jbe .virtual
        xor eax, eax
        cpuid
        cmp ebx, 'Auth'
        jne .unsupported
        cmp edx, 'enti'
        jne .unsupported
        cmp ecx, 'cAMD'
        jne .unsupported
        mov eax, 0x80000000
        cpuid
        cmp eax, 0x8000000a
        jb .unsupported
        mov eax, 0x80000001
        cpuid
        test ecx, 4                     ; SVM
        jz .unsupported
        mov eax, 0x8000000a
        cpuid
        test edx, 1                     ; nested paging
        jz .unsupported
        cmp ebx, 2
        jb .unsupported
        mov ecx, 0xc0010114             ; VM_CR.SVMDIS
        rdmsr
        test eax, 16
        jnz .disabled
        mov ecx, KHV_EFER
        rdmsr
        test eax, 1 << 12               ; another owner of SVM
        jnz .virtual
        mov eax, 1
        cpuid
        and ecx, KHV_V2_ECX
        mov [khv_basic_ecx], ecx
        and edx, 1 << 23               ; MMX shares the saved x87 state
        mov [khv_basic_edx], edx
        mov eax, 0x80000001
        cpuid
        and ecx, 1                     ; LAHF/SAHF in 64-bit mode
        mov [khv_extended_ecx], ecx
        mov byte [khv_ready], 1
        mov eax, 1
        jmp .out
.virtual:
        mov rax, -1
        jmp .out
.unsupported:
        mov rax, -2
        jmp .out
.disabled:
        mov rax, -3
        jmp .out
.create:
        test rbx, rbx
        jnz .out
        cmp esi, 5
        jne .out
        cmp qword [rdi+32], T_INT
        jne .out
        cmp qword [rdi+48], T_VEC
        jne .out
        cmp qword [rdi+64], T_INT
        jne .out
        mov r11, [rdi+72]
        cmp r11, 16
        je .valid_mode
        cmp r11, 32
        je .valid_mode
        cmp r11, 64
        jne .out
.valid_mode:
        mov r9, [rdi+40]               ; MiB
        dec r9
        cmp r9, 512
        jae .out
        inc r9
        shl r9, 20
        mov r10, [rdi+56]
        mov rcx, [r10+VEC_COUNT]
        dec rcx
        cmp r11, 16
        jne .flat_size
        cmp rcx, 262144
        jae .out
        jmp .rom_size_ok
.flat_size:
        cmp rcx, 65536
        jae .out
.rom_size_ok:
        mov rdi, [kpool]
        lea rsi, [r9+KHV_RAM]
        cmp r11, 16
        jne .alloc_guest
        add rsi, KHV_RESET_PAGES*4096
.alloc_guest:
        cmp r9, 128 << 20
        ja .large_alloc
        add rsi, 4095
        push r11
        call pool_alloc
        pop r11
        xor edi, edi
        jmp .got_guest
.large_alloc:
        ; Reserve a contiguous range from the top of the frame arena.
        ; Released ranges can be reused without disturbing the frame list.
        lea rcx, [khv_large_free]
.large_search:
        mov rax, [rcx]
        test rax, rax
        jz .large_fresh
        mov rdi, [rax+KHV_LARGE_SIZE]
        cmp rdi, rsi
        jae .large_reuse
        lea rcx, [rax+KHV_LARGE_NEXT]
        jmp .large_search
.large_reuse:
        mov rdx, [rax+KHV_LARGE_NEXT]
        mov [rcx], rdx
        jmp .got_guest
.large_fresh:
        mov rax, [pmm_end]
        sub rax, rsi
        jc .nomem
        mov rcx, [pmm_next]
        add rcx, 16 << 20             ; leave frames for Moscow
        cmp rax, rcx
        jb .nomem
        mov [pmm_end], rax
        mov rdi, rsi
        shr rsi, 12
        sub [pmm_free_n], rsi
.got_guest:
        test rax, rax
        jz .nomem
        push rdi
        mov [khv_slots+r8*8], rax
        lea rbx, [rax+4095]
        and rbx, -4096
        mov rdi, rbx
        lea rcx, [r9+KHV_RAM]
        cmp r11, 16
        jne .clear_guest
        add rcx, KHV_RESET_PAGES*4096
.clear_guest:
        xor eax, eax
        shr rcx, 3
        rep stosq
        xor eax, eax
.ioapic_reset:
        mov dword [rbx+KHV_IOAPIC_REDIRECT+rax*8], 1 << 16
        inc eax
        cmp eax, 24
        jb .ioapic_reset
        mov word [rbx+KHV_GUEST_FX], 0x37f
        mov dword [rbx+KHV_GUEST_FX+24], 0x1f80
        pop qword [rbx+KHV_LARGE_SIZE]
        mov [rbx+KHV_RAM_SIZE], r9
        mov byte [rbx+KHV_PS2+PS2_CONFIG], 0x30
        mov byte [rbx+KHV_DMA1], 0x0f
        mov byte [rbx+KHV_DMA2], 0x0f
        mov byte [rbx+KHV_PIC1], 0xff
        mov byte [rbx+KHV_PIC2], 0xff
        ; Synthetic PCI bus 0. The IDE controller uses fixed legacy ports
        ; (no native mode, BARs, IRQ routing or bus mastering).
        mov dword [rbx+KHV_PCI_HOST], 0x00011234
        mov dword [rbx+KHV_PCI_HOST+8], 0x06000000
        mov dword [rbx+KHV_PCI_IDE], 0x00021234
        mov dword [rbx+KHV_PCI_IDE+8], 0x01010000
        mov byte [rbx+KHV_PCI_IDE+4], 1
        ; VMCB control area. Trap control/debug registers, exceptions,
        ; external interrupts, CPUID, HLT, I/O, MSRs and SVM instructions.
        mov dword [rbx], 0x011d011d
        mov dword [rbx+4], 0xffff
        mov dword [rbx+8], -1
        mov dword [rbx+12], 0xffffffff
        mov dword [rbx+16], 0x3fff
        lea rdi, [rbx+KHV_IOPM]
        mov [rbx+0x40], rdi
        mov ecx, 5*512
        mov rax, -1
        rep stosq
        lea rax, [rbx+KHV_MSRPM]
        mov [rbx+0x48], rax
        mov dword [rbx+0x58], 1
        mov dword [rbx+0x60], 1 << 24   ; V_INTR_MASKING
        mov byte [rbx+0x90], 1          ; NP_ENABLE
        lea rax, [rbx+KHV_NPT]
        mov [rbx+0xb0], rax
        lea rax, [rbx+KHV_PDPT+7]
        mov [rbx+KHV_NPT], rax
        add rax, 4096
        mov [rbx+KHV_PDPT], rax
        lea rdi, [rbx+KHV_PD]
        lea rcx, [r9+0x1fffff]
        shr rcx, 21
        lea rax, [rbx+KHV_PT+7]
.pd:
        stosq
        add rax, 4096
        loop .pd
        lea rdi, [rbx+KHV_PT]
        lea rax, [rbx+KHV_RAM+7]
        mov rcx, r9
        shr rcx, 12
.pt:
        stosq
        add rax, 4096
        loop .pt
        cmp r11, 16
        je .reset
        ; Start with paging enabled. Identity map the guest with 4 KiB
        ; pages, including the ROM at 7c00. Page tables are guest RAM.
        cmp r11, 64
        je .long_tables
        lea rdi, [rbx+KHV_RAM+0x1000]
        mov eax, 0x20003
        lea rcx, [r9+0x3fffff]
        shr rcx, 22
.gpd:
        stosd
        add eax, 4096
        loop .gpd
        lea rdi, [rbx+KHV_RAM+0x20000]
        mov eax, 3
        mov rcx, r9
        shr rcx, 12
.gpt:
        stosd
        add eax, 4096
        loop .gpt
        jmp .segments
.long_tables:
        ; Guest PML4, PDPT and PD. Map 2 MiB pages beneath the NPT.
        mov dword [rbx+KHV_RAM+0x1000], 0x2003
        mov dword [rbx+KHV_RAM+0x2000], 0x3003
        lea rdi, [rbx+KHV_RAM+0x3000]
        lea rcx, [r9+0x1fffff]
        shr rcx, 21
        mov eax, 0x83
.long_pd:
        stosq
        add eax, 0x200000
        loop .long_pd
.segments:
        ; Flat protected or long mode. Flat segments, no FPU or BIOS.
        mov [rbx+KHV_REGS], r9          ; EBX = RAM bytes
        mov rax, 0x00cf9b000000ffff
        mov [rbx+KHV_RAM+0x508], rax
        mov rax, 0x00cf93000000ffff
        mov [rbx+KHV_RAM+0x510], rax
%assign khv_seg 0x400
%rep 6
        mov word [rbx+khv_seg], 16
        mov word [rbx+khv_seg+2], 0xc93
        mov dword [rbx+khv_seg+4], -1
%assign khv_seg khv_seg+16
%endrep
        mov word [rbx+0x410], 8
        mov word [rbx+0x412], 0xc9b
        mov word [rbx+0x464], 23
        mov dword [rbx+0x468], 0x500
        mov word [rbx+0x484], 0x3ff
        mov word [rbx+0x492], 0x8b
        mov dword [rbx+0x4d0], 1 << 12  ; EFER.SVME
        mov dword [rbx+0x550], 0x1000
        mov dword [rbx+0x558], 0x80000015 ; CR0.PG | ET | EM | PE
        mov dword [rbx+0x560], 0x400
        mov dword [rbx+0x568], 0xffff0ff0
        mov dword [rbx+0x570], 2
        mov dword [rbx+0x578], 0x7c00
        mov dword [rbx+0x5d8], 0x7c00
        mov rax, 0x0007040600070406
        mov [rbx+0x668], rax            ; guest PAT
        cmp r11, 64
        jne .copy_rom
        mov rax, 0x00af9b000000ffff
        mov [rbx+KHV_RAM+0x508], rax
        mov word [rbx+0x412], 0xa9b
        or dword [rbx+0x548], 1 << 5   ; CR4.PAE
        or dword [rbx+0x4d0], (1 << 8) | (1 << 10) ; EFER.LME | LMA
.copy_rom:
        lea rdi, [rbx+KHV_RAM+0x7c00]
        jmp .copy_setup
.reset:
        ; BIOS CMOS memory sizes are in KiB below 16 MiB.
        mov word [rbx+KHV_CMOS+0x15], 640
        mov eax, r9d
        shr eax, 10
        sub eax, 1024
        cmp eax, 15*1024
        jbe .cmos_low_ram
        mov ecx, eax
        sub ecx, 15*1024
        shr ecx, 6
        mov [rbx+KHV_CMOS+0x34], cx
        mov eax, 15*1024
.cmos_low_ram:
        mov [rbx+KHV_CMOS+0x17], ax
        mov [rbx+KHV_CMOS+0x30], ax
        mov byte [rbx+KHV_FIRMWARE], 1
        and dword [rbx], ~1           ; guest CR0 reads
        ; SVM switches the IDTR and GDTR on guest entry and exit. Firmware
        ; can load its own tables using the guest memory mappings.
        and dword [rbx+12], ~((1 << 6) | (1 << 7))   ; SIDT and SGDT
        and dword [rbx+12], ~((1 << 10) | (1 << 11)) ; LIDT and LGDT
        and dword [rbx+12], ~((1 << 12) | (1 << 13)) ; LLDT and LTR
        ; SeaBIOS toggles EFLAGS.ID to probe CPUID. Let the guest CPU
        ; apply stack width and privilege checks for PUSHF and POPF.
        and dword [rbx+12], ~((1 << 16) | (1 << 17))
        ; Let guest INT and IRET use the guest vector table and stack.
        and dword [rbx+12], ~((1 << 20) | (1 << 21))
        ; Host timer interrupts still preempt firmware PAUSE loops.
        and dword [rbx+12], ~(1 << 23)
        ; Alias the last 256 KiB of the first MiB at the top of 32-bit
        ; physical space. The reset fetch is at CS.base + IP = fffffff0.
        lea rax, [rbx+0x14000+7]
        mov [rbx+KHV_PDPT+3*8], rax
        lea rax, [rbx+0x15000+7]
        mov [rbx+0x14000+511*8], rax
        lea rax, [rbx+KHV_RAM+0xc0000+5]
        lea rdi, [rbx+0x15000+448*8]
        mov ecx, 64
.reset_alias:
        stosq
        add rax, 4096
        loop .reset_alias
%assign khv_seg 0x400
%rep 6
        mov word [rbx+khv_seg+2], 0x93
        mov dword [rbx+khv_seg+4], 0xffff
%assign khv_seg khv_seg+16
%endrep
        mov word [rbx+0x410], 0xf000
        mov word [rbx+0x412], 0x9b
        mov dword [rbx+0x418], 0xffff0000
        mov word [rbx+0x464], 0xffff
        mov word [rbx+0x484], 0x3ff
        mov word [rbx+0x492], 0x8b
        mov dword [rbx+0x4d0], 1 << 12
        ; Apply guest paging even with PE clear. The directory preserves
        ; the real-mode address space and redirects the reset ROM alias.
        ; Back the bootstrap tables beyond RAM. Only the hardware page
        ; walker uses these GPAs. No guest linear mapping exposes them.
        lea rax, [rbx+KHV_RESET_PT+7]
        mov [rbx+KHV_PD+(KHV_RESET_GPA>>21)*8], rax
        lea rsi, [rbx+r9+KHV_RAM]
        lea rax, [rsi+7]
        lea rdi, [rbx+KHV_RESET_PT]
        mov ecx, KHV_RESET_PAGES
.reset_nested:
        stosq
        add rax, 4096
        loop .reset_nested
        mov rdi, rsi
        lea rcx, [r9+0x3fffff]
        shr rcx, 22
        mov eax, KHV_RESET_GPA+0x1003
.reset_directory:
        stosd
        add eax, 4096
        loop .reset_directory
        lea rdi, [rsi+0x1000]
        mov rcx, r9
        shr rcx, 12
        mov eax, 3
.reset_pages:
        stosd
        add eax, 4096
        loop .reset_pages
        mov dword [rsi+0xffc], KHV_RESET_GPA+(KHV_RESET_PAGES-1)*4096+3
        lea rdi, [rsi+(KHV_RESET_PAGES-1)*4096+0xf00]
        mov eax, 0xc0001
        mov ecx, 64
.reset_high:
        stosd
        add eax, 4096
        loop .reset_high
        mov dword [rbx+0x550], KHV_RESET_GPA
        mov dword [rbx+0x558], 0xe0000010
        mov dword [rbx+0x560], 0x400
        mov dword [rbx+0x568], 0xffff0ff0
        mov dword [rbx+0x570], 2
        mov dword [rbx+0x578], 0xfff0
        lea rdi, [rbx+KHV_RAM+0x100000]
        sub rdi, [r10+VEC_COUNT]      ; align ROM to the reset vector
.copy_setup:
        mov rcx, [r10+VEC_COUNT]
        mov rsi, [r10+VEC_ITEMS]
.copy:
        mov al, [rsi+8]
        stosb
        add rsi, 16
        loop .copy
        xor eax, eax
        jmp .out
.nomem:
        mov rax, -2
        jmp .out
.step:
        mov [khv_active], rbx
        mov rax, [ticks]
        push rax
        mov eax, 64
        push rax
.again:
        cmp byte [rbx+KHV_FIRMWARE], 1
        jne .enter
        call .timer_irq
        cmp byte [rbx+KHV_HALTED], 0
        jne .yield
.enter:
        call khv_enter
        mov rbx, [khv_active]
        mov rax, [rbx+0x70]
        cmp rax, 0x7c                   ; MSR
        je .firmware_instruction
        cmp rax, 3                      ; read CR3 or CR4
        je .firmware_instruction
        cmp rax, 4
        je .firmware_instruction
        cmp rax, 0x13                   ; write CR3 or CR4
        je .firmware_instruction
        cmp rax, 0x14
        je .firmware_instruction
        cmp rax, 0x10                   ; MOV to CR0
        je .firmware_instruction
        cmp rax, 0x400                  ; nested page fault
        je .firmware_instruction
        cmp rax, 0x4e                   ; guest page fault
        je .firmware_instruction
        cmp rax, 0x72                   ; CPUID
        je .firmware_instruction
        cmp rax, 0x60                   ; host interrupt
        je .yield
        cmp rax, 0x78                   ; HLT
        je .halt
        cmp rax, 0x7b
        jne .fault
        mov rdx, [rbx+0x78]
        mov eax, edx
        test eax, 0x0c
        jnz .string_io
        mov rax, [rbx+0x80]             ; IOIO next RIP
        mov [rbx+0x578], rax
        mov eax, edx
        shr eax, 16
        cmp eax, 0x08
        jb .io_fault
        cmp eax, 0x0f
        jbe .dma_primary
        mov ecx, eax
        and ecx, ~1
        cmp ecx, 0x20
        je .pic_primary
        cmp ecx, 0xa0
        je .pic_secondary
        cmp eax, 0x40
        jb .check_dma_secondary
        cmp eax, 0x43
        jbe .pit
.check_dma_secondary:
        cmp eax, 0x60
        je .ps2
        cmp eax, 0x64
        je .ps2
        cmp eax, 0xd0
        jb .check_pci
        cmp eax, 0xde
        jbe .dma_secondary
.check_pci:
        cmp eax, 0xcf8
        je .pci_address
        cmp eax, 0xcfb
        je .pci_probe
        cmp eax, 0xcfc
        jb .check_ide
        cmp eax, 0xcff
        jbe .pci_data
.check_ide:
        cmp eax, 0x376
        je .atapi
        lea ecx, [rax-0x170]
        cmp ecx, 7
        jbe .atapi
        cmp eax, 0x3f6
        je .atapi
        cmp eax, 0x1f0
        jb .check_parallel
        cmp eax, 0x1f7
        jbe .atapi
.check_parallel:
        lea ecx, [rax-0x278]
        cmp ecx, 2
        jbe .legacy_port_absent
        lea ecx, [rax-0x378]
        cmp ecx, 2
        jbe .legacy_port_absent
        lea ecx, [rax-0x3bc]
        cmp ecx, 2
        jbe .legacy_port_absent
.check_cmos:
        cmp ax, 0x3d4
        je .crtc
        cmp ax, 0x3d5
        je .crtc
        cmp ax, 0x510
        je .fw_select
        cmp ax, 0x511
        je .fw_data
        ; Linux clears the legacy x87 IRQ latch and resets the external
        ; coprocessor before entering protected mode. Neither is attached.
        cmp ax, 0xf0
        je .post_delay
        cmp ax, 0xf1
        je .post_delay
        ; No DMA page registers or DMA transfers are attached.
        cmp ax, 0x87
        je .legacy_port_absent
        cmp ax, 0x80
        je .post_delay
        cmp ax, 0x92
        je .system_control
        cmp ax, 0x70
        je .cmos
        cmp ax, 0x71
        je .cmos
        lea ecx, [rax-0x3f8]
        cmp ecx, 7
        jbe .uart
        ; SeaBIOS also probes the three unpopulated COM ports.
        lea ecx, [rax-0x2f8]
        cmp ecx, 7
        jbe .legacy_port_absent
        lea ecx, [rax-0x3e8]
        cmp ecx, 7
        jbe .legacy_port_absent
        lea ecx, [rax-0x2e8]
        cmp ecx, 7
        jbe .legacy_port_absent
        test dl, 1
        jnz .io_fault
        cmp ax, 0xe9
        je .output
        jmp .io_fault
.crtc:
        ; The Linux decompressor updates the text cursor even with
        ; serial output. Model only the two position registers.
        cmp byte [rbx+KHV_FIRMWARE], 1
        jne .io_fault
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10
        jne .crtc_word
        lea rdi, [rbx+KHV_CRTC_INDEX]
        cmp ax, 0x3d4
        je .crtc_access
        movzx ecx, byte [rdi]
        sub ecx, 0x0e
        cmp ecx, 1
        ja .legacy_port_absent
        lea rdi, [rbx+KHV_CRTC_CURSOR+rcx]
.crtc_access:
        mov al, [rdi]
        test dl, 1
        jnz .in
        mov al, [rbx+0x5f8]
        mov [rdi], al
        jmp .next
.crtc_word:
        ; OUTW to the index port writes the selector and data together.
        cmp ecx, 0x20
        jne .io_fault
        cmp ax, 0x3d4
        jne .io_fault
        test dl, 1
        jnz .io_fault
        movzx ecx, byte [rbx+0x5f8]
        mov [rbx+KHV_CRTC_INDEX], cl
        sub ecx, 0x0e
        cmp ecx, 1
        ja .next
        mov al, [rbx+0x5f9]
        mov [rbx+KHV_CRTC_CURSOR+rcx], al
        jmp .next
.post_delay:
        ; POST/debug and I/O delay writes complete inside the guest.
        cmp byte [rbx+KHV_FIRMWARE], 1
        jne .io_fault
        and edx, 0x71
        cmp edx, 0x10
        jne .io_fault
        jmp .next
.legacy_port_absent:
        ; An unattached port reads high and ignores byte writes.
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10
        jne .io_fault
        test dl, 1
        jz .next
        mov al, 0xff
        jmp .in
; Polled 8042 controller for firmware. Replies are packed low byte first.
.ps2:
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10
        jne .io_fault
        lea rdi, [rbx+KHV_PS2]
        test dl, 1
        jnz .ps2_read
        cmp al, 0x64
        mov al, [rbx+0x5f8]
        je .ps2_command
        xor ecx, ecx
        xchg cl, [rdi+PS2_PENDING]
        cmp cl, 0x60
        je .ps2_config
        cmp cl, 0xd1
        je .ps2_output
        cmp cl, 0xd3
        je .ps2_aux_loopback
        cmp cl, 0xd4
        je .ps2_mouse
        ; Keyboard commands and their arguments.
        and byte [rdi+PS2_CONFIG], ~0x10
        cmp byte [rdi+PS2_PARAM], 0
        jne .ps2_argument
        cmp al, 0xff
        je .ps2_reset
        cmp al, 0xf2
        je .ps2_identify
        cmp al, 0xed
        je .ps2_parameter
        cmp al, 0xf0
        je .ps2_parameter
        cmp al, 0xf3
        je .ps2_parameter
        cmp al, 0xf4
        jb .io_fault
        cmp al, 0xf6
        ja .io_fault
        jmp .ps2_ack
.ps2_parameter:
        mov [rdi+PS2_PARAM], al
        jmp .ps2_ack
.ps2_argument:
        xor ecx, ecx
        xchg cl, [rdi+PS2_PARAM]
        cmp cl, 0xf0
        jne .ps2_ack
        test al, al
        jnz .ps2_ack
        mov eax, 0x02fa
        jmp .ps2_two
.ps2_ack:
        mov al, 0xfa
        jmp .ps2_one
.ps2_reset:
        mov eax, 0xaafa
.ps2_two:
        mov cl, 2
        jmp .ps2_reply
.ps2_identify:
        mov eax, 0x83abfa
        mov cl, 3
        jmp .ps2_reply
.ps2_aux_loopback:
        ; D3 stages a controller-generated byte tagged as auxiliary data.
        ; It works without a mouse on the auxiliary port.
        mov cl, 0x21
        jmp .ps2_reply
.ps2_mouse:
        ; Auxiliary port has no attached mouse. Report a resend.
        mov al, 0xfe
        mov cl, 0x21
        jmp .ps2_reply
.ps2_config:
        mov [rdi+PS2_CONFIG], al
        jmp .next
.ps2_output:
        test al, 1                     ; active-low reset, A20 stays high
        jnz .next
        mov eax, 3
        jmp .finish
.ps2_command:
        mov byte [rdi+PS2_PENDING], 0
        cmp al, 0x20
        je .ps2_get_config
        cmp al, 0x60
        je .ps2_pending
        cmp al, 0xd1
        je .ps2_pending
        cmp al, 0xd3
        je .ps2_pending
        cmp al, 0xd4
        je .ps2_pending
        cmp al, 0xaa
        je .ps2_self_test
        cmp al, 0xab
        je .ps2_test_port
        cmp al, 0xa9
        je .ps2_test_port
        cmp al, 0xd0
        je .ps2_get_output
        cmp al, 0xfe
        je .ps2_output
        mov cl, 0x10
        cmp al, 0xad
        je .ps2_disable
        cmp al, 0xae
        je .ps2_enable
        mov cl, 0x20
        cmp al, 0xa7
        je .ps2_disable
        cmp al, 0xa8
        jne .io_fault
.ps2_enable:
        not cl
        and [rdi+PS2_CONFIG], cl
        jmp .next
.ps2_disable:
        or [rdi+PS2_CONFIG], cl
        jmp .next
.ps2_pending:
        mov [rdi+PS2_PENDING], al
        jmp .next
.ps2_get_output:
        mov al, 3
        jmp .ps2_one
.ps2_get_config:
        mov al, [rdi+PS2_CONFIG]
        jmp .ps2_one
.ps2_self_test:
        or byte [rdi+PS2_CONFIG], 4
        mov al, 0x55
        jmp .ps2_one
.ps2_test_port:
        xor eax, eax
.ps2_one:
        mov cl, 1
.ps2_reply:
        mov [rdi+PS2_BYTES], eax
        mov [rdi+PS2_COUNT], cl
        jmp .next
.ps2_read:
        cmp al, 0x64
        je .ps2_status
        xor eax, eax
        cmp byte [rdi+PS2_COUNT], 0
        je .in
        mov al, [rdi+PS2_BYTES]
        shr dword [rdi+PS2_BYTES], 8
        and byte [rdi+PS2_COUNT], 3
        dec byte [rdi+PS2_COUNT]
        jmp .in
.ps2_status:
        mov al, [rdi+PS2_CONFIG]
        and al, 4
        cmp byte [rdi+PS2_COUNT], 0
        je .in
        mov cl, [rdi+PS2_COUNT]
        and cl, 0x20
        or al, cl
        or al, 1
        jmp .in
; Binary PIT counter programming. Elapsed time follows Moscow's 100 Hz
; clock. Counters and latches are per guest. No IRQ is generated here.
.pit:
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10
        jne .io_fault
        sub eax, 0x40
        cmp eax, 3
        je .pit_control
        lea eax, [rax+rax*2]
        lea rdi, [rbx+KHV_PIT+rax*8]
        test dl, 1
        jnz .pit_read
        mov al, [rbx+0x5f8]
        movzx ecx, byte [rdi+PIT_ACCESS]
        cmp ecx, 2
        je .pit_high_write
        cmp ecx, 3
        jne .pit_low_write
        xor byte [rdi+PIT_PHASE], 1
        jz .pit_pair_write
        mov [rdi+PIT_PENDING], al
        jmp .next
.pit_pair_write:
        mov ah, al
        mov al, [rdi+PIT_PENDING]
        jmp .pit_load
.pit_high_write:
        mov ah, al
        xor al, al
        jmp .pit_load
.pit_low_write:
        movzx eax, al
.pit_load:
        mov [rdi+PIT_RELOAD], ax
        mov rax, [ticks]
        mov [rdi+PIT_EPOCH], rax
        lea rcx, [rbx+KHV_PIT]
        cmp rdi, rcx
        jne .next
        mov [rbx+KHV_TIMER_LAST], rax
        mov al, [rbx+KHV_TIMER_MODE]
        and al, 6
        cmp al, 4
        sete byte [rbx+KHV_TIMER_ON]
        jmp .next
.pit_control:
        test dl, 1
        jnz .io_fault
        movzx ecx, byte [rbx+0x5f8]
        mov eax, ecx
        shr eax, 6
        cmp eax, 3
        jne .pit_select
        ; SeaBIOS uses count-only read-back for channel zero (0xd2).
        cmp cl, 0xd2
        jne .io_fault
        lea rdi, [rbx+KHV_PIT]
        jmp .pit_latch
.pit_select:
        lea eax, [rax+rax*2]
        lea rdi, [rbx+KHV_PIT+rax*8]
        mov eax, ecx
        shr eax, 4
        and eax, 3
        jz .pit_latch
        test cl, 1                     ; BCD counting is unsupported
        jnz .io_fault
        lea rsi, [rbx+KHV_PIT]
        cmp rdi, rsi
        jne .pit_set_access
        mov [rbx+KHV_TIMER_MODE], cl
        mov byte [rbx+KHV_TIMER_ON], 0
.pit_set_access:
        mov [rdi+PIT_ACCESS], al
        mov byte [rdi+PIT_PHASE], 0
        mov byte [rdi+PIT_READ_PHASE], 0
        mov byte [rdi+PIT_LATCHED], 0
        jmp .next
.pit_latch:
        cmp byte [rdi+PIT_LATCHED], 0
        jne .next
        call .pit_count
        mov [rdi+PIT_SNAPSHOT], ax
        mov byte [rdi+PIT_LATCHED], 1
        jmp .next
.pit_read:
        call .pit_count
        cmp byte [rdi+PIT_LATCHED], 0
        je .pit_read_byte
        mov ax, [rdi+PIT_SNAPSHOT]
.pit_read_byte:
        cmp byte [rdi+PIT_ACCESS], 2
        je .pit_high_read
        cmp byte [rdi+PIT_ACCESS], 3
        jne .pit_read_done
        xor byte [rdi+PIT_READ_PHASE], 1
        jnz .in
.pit_high_read:
        mov al, ah
.pit_read_done:
        mov byte [rdi+PIT_LATCHED], 0
        jmp .in
.pit_count:
        push rdx
        movzx ecx, word [rdi+PIT_RELOAD]
        test ecx, ecx
        jnz .pit_period
        mov ecx, 65536
.pit_period:
        mov rax, [ticks]
        sub rax, [rdi+PIT_EPOCH]
        imul rax, 11932
        xor edx, edx
        div rcx
        mov eax, ecx
        sub eax, edx
        pop rdx
        ret
; SeaBIOS interleaves writes to the two PICs. Each advances independently.
.pic_primary:
        lea rdi, [rbx+KHV_PIC1]
        jmp .pic
.pic_secondary:
        lea rdi, [rbx+KHV_PIC2]
.pic:
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10
        jne .io_fault
        test dl, 1
        jnz .pic_read
        test al, 1
        mov al, [rbx+0x5f8]
        jnz .pic_data
        test al, 0x10                  ; ICW1 restarts initialization
        jz .pic_command
        mov qword [rdi], 0
        mov [rdi+1], al
        mov byte [rdi+KHV_PIC_STEP], 2
        jmp .next
.pic_command:
        cmp al, 0x0a
        je .pic_select_read
        cmp al, 0x0b
        je .pic_select_read
        cmp al, 0x20
        je .pic_eoi
        movzx ecx, al
        and al, 0xf8
        cmp al, 0x60
        jne .io_fault
        and ecx, 7
        mov al, 1
        shl al, cl
        not al
        and [rdi+PIC_ISR], al
        jmp .next
.pic_select_read:
        and al, 1
        mov [rdi+PIC_READ_ISR], al
        jmp .next
.pic_eoi:
        mov byte [rdi+PIC_ISR], 0
        jmp .next
.pic_data:
        movzx ecx, byte [rdi+KHV_PIC_STEP]
        test ecx, ecx
        jz .pic_mask
        cmp ecx, 2
        jne .pic_store
        and al, 0xf8                   ; aligned 8086 interrupt vector base
.pic_store:
        mov [rdi+rcx], al
        cmp ecx, 4
        je .pic_ready
        cmp ecx, 3
        je .pic_check_icw4
        test byte [rdi+1], 2           ; single mode skips ICW3
        jnz .pic_check_icw4
        mov byte [rdi+KHV_PIC_STEP], 3
        jmp .next
.pic_check_icw4:
        test byte [rdi+1], 1
        jz .pic_ready
        mov byte [rdi+KHV_PIC_STEP], 4
        jmp .next
.pic_ready:
        mov byte [rdi+KHV_PIC_STEP], 0
        jmp .next
.pic_mask:
        mov [rdi], al
        jmp .next
.pic_read:
        and al, 1
        jnz .pic_read_mask
        cmp byte [rdi+PIC_READ_ISR], 0
        je .in
        mov al, [rdi+PIC_ISR]
        jmp .in
.pic_read_mask:
        mov al, [rdi]
        jmp .in
; 8237 initialization only. No device can request a DMA transfer.
.dma_secondary:
        test al, 1
        jnz .io_fault
        sub eax, 0xc0
        shr eax, 1                      ; even ports D0..DE map to 08..0F
        lea rdi, [rbx+KHV_DMA2]
        jmp .dma_control
.dma_primary:
        lea rdi, [rbx+KHV_DMA1]
.dma_control:
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10
        jne .io_fault
        test dl, 1
        jnz .dma_read
        movzx ecx, byte [rbx+0x5f8]
        cmp al, 0x0d                    ; master clear masks all channels
        je .dma_reset
        cmp al, 0x0e
        je .dma_clear_masks
        cmp al, 0x0f
        je .dma_write_masks
        cmp al, 0x0b
        je .dma_mode
        cmp al, 0x0a
        jne .io_fault
        mov eax, 1
        and ecx, 3
        shl eax, cl
        test byte [rbx+0x5f8], 4        ; bit 2 sets or clears a mask
        jnz .dma_mask
        not al
        and [rdi], al
        jmp .next
.dma_mask:
        or [rdi], al
        jmp .next
.dma_mode:
        mov eax, ecx
        and ecx, 3
        mov [rdi+1+rcx], al
        jmp .next
.dma_reset:
        mov byte [rdi], 0x0f
        jmp .next
.dma_clear_masks:
        xor ecx, ecx
.dma_write_masks:
        and cl, 0x0f
        mov [rdi], cl
        jmp .next
.dma_read:
        cmp al, 0x08
        je .dma_idle
        cmp al, 0x0f
        jne .io_fault
        mov al, [rdi]
        jmp .in
.dma_idle:
        xor eax, eax                    ; no requests or terminal counts
        jmp .in
; Configuration mechanism 1. The latch and configuration spaces are
; private to this slot and cleared when a new guest is created.
.pci_probe:
        ; Linux writes a byte here before probing configuration mechanism 1.
        ; Only dword cycles at CF8 alter the mechanism 1 address latch.
        and edx, 0x71
        cmp edx, 0x10
        jne .io_fault
        jmp .next
.pci_address:
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x40
        jne .io_fault
        mov eax, [rbx+KHV_PCI_ADDR]
        test dl, 1
        jnz .pci_in32
        mov eax, [rbx+0x5f8]
        and eax, 0x80fffffc
        mov [rbx+KHV_PCI_ADDR], eax
        jmp .next
.pci_data:
        and eax, 3
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10
        je .pci_lookup
        cmp ecx, 0x20
        je .pci_word
        cmp ecx, 0x40
        jne .io_fault
        test eax, eax
        jnz .io_fault
.pci_word:
        test al, 1
        jnz .io_fault
.pci_lookup:
        mov edi, [rbx+KHV_PCI_ADDR]
        movzx esi, dil
        and edi, 0xffffff00
        lea r8, [rbx+KHV_PCI_HOST]
        cmp edi, 0x80000000
        je .pci_present
        lea r8, [rbx+KHV_PCI_IDE]
        cmp edi, 0x80000800
        je .pci_present
        test dl, 1
        jz .next
        mov eax, -1
        jmp .pci_input
.pci_present:
        test dl, 1
        jnz .pci_read
        test eax, eax
        jnz .next
        ; Only IDE command.IO is writable. Ignore BAR sizing writes.
        cmp edi, 0x80000800
        jne .next
        cmp esi, 4
        jne .next
        mov al, [rbx+0x5f8]
        and al, 1
        mov [r8+4], al
        jmp .next
.pci_read:
        ; Fetch an aligned dword and select the addressed byte lane.
        lea ecx, [rax*8]
        mov eax, [r8+rsi]
        shr eax, cl
.pci_input:
        test dl, 0x10
        jnz .in
        test dl, 0x20
        jnz .pci_in16
.pci_in32:
        mov [rbx+0x5f8], rax
        jmp .next
.pci_in16:
        mov [rbx+0x5f8], ax
        jmp .next
.string_io:
        test word [rbx+0x4d0], 1 << 10 ; guest-defined linear mappings
        jnz .io_fault
        ; REP INSW/OUTSW on the primary data register with 32-bit offsets.
        ; QEMU SVM may omit the address-size field. Check the actual
        ; instruction bytes to verify 32-bit addressing and segment choice.
        mov ecx, edx
        and ecx, 0xffff007c
        cmp ecx, 0x01f0002c
        jne .io_fault
        test byte [rbx+KHV_PCI_IDE+4], 1
        jz .io_fault
        movzx ecx, word [rbx+0x412]
        test ecx, 0x200               ; 64-bit code is unsupported
        jnz .io_fault
        mov rcx, [rbx+0x418]
        add rcx, [rbx+0x578]
        lea rsi, [rcx+3]
        cmp rsi, [rbx+KHV_RAM_SIZE]
        ja .io_fault
        lea rsi, [rbx+KHV_RAM+rcx]
        lea rdi, [rbx+0x430]           ; default OUTSW source is DS
        cmp byte [rsi], 0x26
        jne .string_prefixes
        inc rsi
        inc rcx
        add rcx, 3
        cmp rcx, [rbx+KHV_RAM_SIZE]
        ja .io_fault
        lea rdi, [rbx+0x400]           ; SeaBIOS packet source is ES
.string_prefixes:
        mov eax, 0x66                 ; 32-bit code needs a word override
        test word [rbx+0x412], 0x400
        jnz .string_check_prefix
        mov eax, 0x67                 ; 16-bit code needs a 32-bit address
.string_check_prefix:
        mov ah, 0xf3
        cmp [rsi], ax
        je .string_opcode
        xchg al, ah
        cmp [rsi], ax
        jne .io_fault
.string_opcode:
        mov ecx, [rbx+KHV_REGS+8]
        test ecx, ecx
        jz .string_empty
        mov eax, [rbx+KHV_REGS+32]     ; ES:EDI
        test dl, 1
        jz .string_output
        lea rdi, [rbx+0x400]
        cmp byte [rsi+2], 0x6d
        jne .io_fault
        jmp .string_bounds
.string_output:
        cmp byte [rsi+2], 0x6f
        jne .io_fault
        mov eax, [rbx+KHV_REGS+24]     ; source offset ESI
.string_bounds:
        ; In 32-bit mode segment bases are 32-bit. Reject wraparound.
        mov rsi, [rdi+8]
        cmp rsi, [rbx+KHV_RAM_SIZE]
        jae .io_fault
        mov [rbx+KHV_STRING_BASE], rsi
        ; Validate through the next batch boundary.
        dec ecx
        and ecx, KHV_ATAPI_BATCH-1
        add ecx, ecx
        test word [rbx+0x570], 0x400
        jz .string_forward
        cmp eax, ecx
        jb .io_fault
        xor ecx, ecx
.string_forward:
        lea rax, [rax+rcx+1]
        mov ecx, [rdi+4]
        cmp rax, rcx
        ja .io_fault
        add rax, rsi
        cmp rax, [rbx+KHV_RAM_SIZE]
        jae .io_fault
        mov eax, 0x301f0               ; string device request + port
        and edx, 1
        shl edx, 12
        or eax, edx
        jmp .finish
.string_empty:
        mov rax, [rbx+0x80]
        mov [rbx+0x578], rax
        jmp .next
.atapi:
        ; Forward scalar byte or word operations to the kernel device model.
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10
        je .atapi_decode
        cmp ecx, 0x20
        jne .io_fault
.atapi_decode:
        ; Only the primary IDE channel is populated.
        cmp eax, 0x376
        je .ide_absent
        cmp eax, 0x1f0
        jb .ide_absent
        test byte [rbx+KHV_PCI_IDE+4], 1
        jnz .atapi_exit
.ide_absent:
        test dl, 1
        jz .next
        mov eax, -1
        jmp .pci_input
.atapi_exit:
        and edx, 1
        lea eax, [eax+eax+edx+0x20000]
        jmp .finish
.output:
        mov al, [rbx+0x5f8]
        cmp al, 13
        je .next
        cmp al, 10
        je .append
        cmp al, 32
        jb .next
        cmp al, 126
        ja .next
.append:
        mov ecx, [rbx+KHV_LENGTH]
        cmp ecx, 1024
        jb .store
        lea rdi, [rbx+KHV_OUTPUT]
        lea rsi, [rdi+256]
        mov ecx, 768
        rep movsb
        mov ecx, 768
.store:
        mov [rbx+KHV_OUTPUT+rcx], al
        inc ecx
        mov [rbx+KHV_LENGTH], ecx
        jmp .next
; SeaBIOS probes QEMU fw_cfg. No such device is attached to KHV.
.fw_select:
        cmp byte [rbx+KHV_FIRMWARE], 1
        jne .io_fault
        and edx, 0x71
        cmp edx, 0x20                  ; OUTW selector
        jne .io_fault
        jmp .next
.fw_data:
        cmp byte [rbx+KHV_FIRMWARE], 1
        jne .io_fault
        and edx, 0x71
        cmp edx, 0x11                  ; INB signature
        jne .io_fault
        mov al, 0xff
        jmp .in
.system_control:
        ; A20 is permanently enabled in KHV's guest address map.
        ; Port 92 is virtual: never forward a reset request to the host.
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10
        jne .io_fault
        test dl, 1
        jnz .system_control_read
        test byte [rbx+0x5f8], 1
        jz .next
        mov eax, 3                    ; guest requested reset
        jmp .finish
.system_control_read:
        mov eax, 2                    ; A20 enabled, reset inactive
        jmp .in
.cmos:
        ; Guest-local CMOS scratch registers. Never touch host CMOS or NMI.
        mov ecx, edx
        and ecx, 0x70
        cmp ecx, 0x10                  ; IOIO byte width
        jne .io_fault
        movzx ecx, byte [rbx+KHV_CMOS_INDEX]
        cmp ax, 0x70
        jne .cmos_data
        test dl, 1
        jnz .cmos_index_read
        mov al, [rbx+0x5f8]
        and al, 0x7f
        mov [rbx+KHV_CMOS_INDEX], al
        jmp .next
.cmos_index_read:
        mov eax, ecx
        jmp .in
.cmos_data:
        test dl, 1
        jnz .cmos_read
        mov al, [rbx+0x5f8]
        mov [rbx+KHV_CMOS+rcx], al
        jmp .next
.cmos_read:
        mov al, [rbx+KHV_CMOS+rcx]
        jmp .in
.uart:
        mov esi, edx
        and esi, 0x70
        cmp esi, 0x10
        jne .io_fault
        lea rdi, [rbx+KHV_UART]
        cmp ecx, 1
        ja .uart_control
        test byte [rdi+3], 0x80       ; divisor latch access bit
        jz .uart_data
        add ecx, 8
        jmp .uart_register
.uart_data:
        test ecx, ecx
        jnz .uart_register
        test dl, 1
        jz .uart_transmit
        xor eax, eax
        xchg al, [rbx+KHV_INPUT]
        jmp .in
.uart_transmit:
        mov byte [rdi+10], 1          ; transmitter emptied
        jmp .output
.uart_control:
        cmp ecx, 2
        je .uart_fifo
        cmp ecx, 5
        je .uart_lsr
        cmp ecx, 6
        je .uart_msr
.uart_register:
        test dl, 1
        jnz .uart_read
        mov al, [rbx+0x5f8]
        cmp ecx, 1
        jne .uart_store
        and al, 0x0f
        test al, 2
        jz .uart_store
        test byte [rdi+1], 2
        jnz .uart_store
        mov byte [rdi+10], 1          ; THRE interrupt newly enabled
.uart_store:
        mov [rdi+rcx], al
        jmp .next
.uart_read:
        mov al, [rdi+rcx]
        jmp .in
.uart_fifo:
        test dl, 1
        jnz .uart_iir
        mov al, [rbx+0x5f8]
        mov [rdi+2], al
        test al, 2                    ; clear receive FIFO
        jz .next
        mov byte [rbx+KHV_INPUT], 0
        jmp .next
.uart_iir:
        mov al, 1                     ; no interrupt pending by default
        test byte [rdi+1], 2
        jz .uart_iir_fifo
        cmp byte [rdi+10], 0
        je .uart_iir_fifo
        mov al, 2                     ; THRE interrupt identification
        mov byte [rdi+10], 0
.uart_iir_fifo:
        test byte [rdi+2], 1
        jz .in
        or al, 0xc0                   ; FIFOs enabled
        jmp .in
.uart_msr:
        test dl, 1
        jz .next
        xor eax, eax
        jmp .in
.uart_lsr:
        test dl, 1
        jz .next
        cmp byte [rbx+KHV_INPUT], 0
        setne al
        or al, 0x60
.in:
        test dl, 0x40                  ; dword input clears upper RAX
        jz .narrow
        mov qword [rbx+0x5f8], 0
.narrow:
        test dl, 0x20                  ; word input replaces AX
        jz .byte
        mov byte [rbx+0x5f9], 0
.byte:
        mov [rbx+0x5f8], al
.next:
        mov rax, [ticks]
        cmp rax, [rsp+8]
        jne .yield
        dec qword [rsp]
        jnz .again
.yield:
        xor eax, eax
        jmp .finish
.halt:
        cmp byte [rbx+KHV_FIRMWARE], 1
        jne .halt_exit
        test word [rbx+0x570], 0x200   ; IF
        jz .halt_exit
        test word [rbx+0x4d0], 1 << 10
        jnz .long_instruction
        mov rax, [rbx+0x418]
        add rax, [rbx+0x578]
        cmp rax, [rbx+KHV_RAM_SIZE]
        jae .halt_exit
        cmp byte [rbx+KHV_RAM+rax], 0xf4
        jne .halt_exit
.halt_wait:
        inc qword [rbx+0x578]
        and byte [rbx+0x68], ~1       ; HLT retires the STI shadow
        mov byte [rbx+KHV_HALTED], 1
        jmp .yield
.halt_exit:
        mov eax, 1
        jmp .finish
.timer_irq:
        ; Deliver IRQ0 and IRQ1 on the primary PIC's programmed vectors.
        ; Timer ticks coalesce while masked or in service.
        test word [rbx+0x570], 0x200
        jz .timer_done
        test byte [rbx+0x68], 1       ; interrupt shadow
        jnz .timer_done
        test byte [rbx+0xab], 0x80    ; event already queued
        jnz .timer_done
        cmp byte [rbx+KHV_PIC1+KHV_PIC_STEP], 0
        jne .timer_done
        cmp byte [rbx+KHV_PIC1+PIC_ISR], 0
        jne .timer_done
        ; Check keyboard before the periodic timer. The guest can return
        ; to HLT after every tick, so a due PIT must not starve input.
        test byte [rbx+KHV_PIC1], 2
        jnz .pit_irq
        mov al, [rbx+KHV_PS2+PS2_CONFIG]
        and al, 0x11
        cmp al, 1
        jne .pit_irq
        mov al, [rbx+KHV_PS2+PS2_COUNT]
        test al, 0x20
        jnz .pit_irq
        test al, 3
        jz .pit_irq
        mov ecx, 1
        jmp .pic_deliver
.pit_irq:
        cmp byte [rbx+KHV_TIMER_ON], 1
        jne .timer_done
        test byte [rbx+KHV_PIC1], 1
        jnz .timer_done
        mov rax, [ticks]
        sub rax, [rbx+KHV_TIMER_LAST]
        imul rax, 11932
        movzx ecx, word [rbx+KHV_PIT+PIT_RELOAD]
        test ecx, ecx
        jnz .timer_period
        mov ecx, 65536
.timer_period:
        cmp rax, rcx
        jb .timer_done
        mov rax, [ticks]
        mov [rbx+KHV_TIMER_LAST], rax
        xor ecx, ecx
        jmp .pic_deliver
.pic_deliver:
        movzx eax, byte [rbx+KHV_PIC1+2]
        add eax, ecx
        or eax, 0x80000000           ; EVENTINJ valid, external interrupt
        mov [rbx+0xa8], eax
        mov byte [rbx+KHV_HALTED], 0
        test byte [rbx+KHV_PIC1+4], 2 ; auto EOI
        jnz .timer_done
        mov al, 1
        shl al, cl
        mov [rbx+KHV_PIC1+PIC_ISR], al
.timer_done:
        ret
.firmware_instruction:
        cmp byte [rbx+KHV_FIRMWARE], 1
        jne .fault
        test word [rbx+0x4d0], 1 << 10
        jnz .long_instruction
        cmp eax, 0x400
        je .fault
        jmp .bootstrap_instruction
.long_instruction:
        ; Fetch a short unprefixed instruction through the guest's
        ; four-level tables. Never dereference a guest address directly.
        cmp eax, 0x4e
        je .fault
        mov r8, [rbx+0x578]
        test word [rbx+0x412], 0x200
        jnz .linear
        add r8, [rbx+0x418]
.linear:
        cmp byte [rbx+0x70], 0x78
        je .walk_start
        mov eax, r8d
        and eax, 4095
        cmp eax, 4094                 ; no split instruction fetches
        ja .fault
        jb .walk_start
        cmp byte [rbx+0x70], 0x14     ; MOV to CR4 needs three bytes
        je .fault
        cmp byte [rbx+0x70], 0x10
        je .fault
.walk_start:
        mov rdx, [rbx+0x550]
        mov ecx, 39
        mov r9, 0x000ffffffffff000
.walk:
        and rdx, r9
        cmp rdx, [rbx+KHV_RAM_SIZE]
        jae .fault
        mov rax, r8
        shr rax, cl
        and eax, 511
        lea rdi, [rbx+KHV_RAM+rdx]
        mov rdx, [rdi+rax*8]
        test dl, 1
        jz .fault
        cmp ecx, 12
        je .leaf
        test dl, 0x80
        jz .descend
        cmp ecx, 39
        je .fault
.leaf:
        mov rax, -1
        shl rax, cl
        and rdx, r9
        and rdx, rax
        not rax
        and rax, r8
        lea rcx, [rdx+rax]
        cmp byte [rbx+0x70], 0x78
        jne .firmware_low
        cmp rcx, [rbx+KHV_RAM_SIZE]
        jae .fault
        cmp byte [rbx+KHV_RAM+rcx], 0xf4
        jne .fault
        jmp .halt_wait
.descend:
        sub ecx, 9
        jmp .walk
.bootstrap_instruction:
        ; Only inspect bytes in the firmware's fixed identity mappings.
        ; CR3 and CR4 writes are intercepted, so these cannot be remapped.
        mov rcx, [rbx+0x418]           ; CS.base
        add rcx, [rbx+0x578]           ; RIP
        mov eax, 0xfffc0000
        cmp rcx, rax
        jb .firmware_low
        mov eax, 0xfffffffe
        cmp rcx, rax
        ja .fault
        mov eax, 0xfff00000
        sub rcx, rax
.firmware_low:
        mov rdi, [rbx+KHV_RAM_SIZE]
        lea rax, [rcx+2]
        cmp rax, rdi
        ja .fault
        lea rsi, [rbx+KHV_RAM+rcx]
        cmp word [rbx+0x70], 0x400
        je .long_apic_read
        cmp byte [rbx+0x70], 0x72
        je .firmware_cpuid
        cmp byte [rbx+0x70], 0x4e
        je .firmware_apic_version
        cmp byte [rbx+0x70], 0x7c
        je .check_msr
        lea rax, [rcx+3]
        cmp rax, rdi
        ja .fault
        movzx edx, byte [rbx+0x70]
        movzx ecx, byte [rsi+2]
        ; ModRM must name a register and agree with the SVM exit.
        mov eax, edx
        and eax, 15
        lea eax, [rax*8+0xc0]
        sub ecx, eax
        cmp ecx, 7
        ja .fault
        test ecx, ecx
        lea rdi, [rbx+0x5f8]
        jz .cr_operand
        lea rdi, [rbx+0x5d8]
        cmp ecx, 4
        je .cr_operand
        movzx ecx, byte [khv_cr_gpr+rcx]
        lea rdi, [rbx+KHV_REGS+rcx*8]
.cr_operand:
        test dl, 16
        jz .cr_read
        cmp word [rsi], 0x220f
        jne .fault
        mov eax, [rdi]
        cmp dl, 0x13
        je .write_cr3
        cmp dl, 0x14
        je .write_cr4
        test word [rbx+0x4d0], 1 << 10
        jnz .long_cr0
        cmp byte [rbx+KHV_LME], 1
        jne .bootstrap_pe
        bt eax, 31
        jnc .bootstrap_pe
        test al, 1
        jz .fault
        test eax, ~0xe005003f
        jnz .fault
        mov rcx, [rbx+KHV_CR4]
        test cl, 0x20
        jz .fault
        mov rdx, [rbx+KHV_CR3]
        cmp rdx, [rbx+KHV_RAM_SIZE]
        jae .fault
        ; Commit the vCPU's own PML4 and enter compatibility mode. The
        ; guest's far transfer selects 64-bit code. NPT stays in force.
        mov [rbx+0x548], rcx
        mov [rbx+0x550], rdx
        or eax, 0x10
        mov [rbx+0x558], rax
        or word [rbx+0x4d0], (1 << 8) | (1 << 10)
        mov qword [rbx+KHV_PD+(KHV_RESET_GPA>>21)*8], 0
        ; Linux populates its direct map in its own page-fault handler.
        and dword [rbx+8], ~(1 << 14)
        and dword [rbx+12], ~(1 << 25) ; guest INVLPG, scoped to its ASID
        and dword [rbx+12], ~(1 << 14) ; guest RDTSC uses the SVM TSC offset
        and dword [rbx], ~((1 << 2) | (1 << 3) | (1 << 4) | (1 << 18) | (1 << 19))
        jmp .cr_done
.long_cr0:
        ; Keep PE and PG set. Accept only the existing architectural mask.
        mov ecx, eax
        and ecx, 0x80000001
        cmp ecx, 0x80000001
        jne .fault
        test eax, ~0xe005003f
        jnz .fault
        bt eax, 29
        jnc .long_cr0_apply
        bt eax, 30
        jnc .fault
.long_cr0_apply:
        or eax, 0x10
        mov [rbx+0x558], rax
        jmp .cr_done
.bootstrap_pe:
        and eax, 1
        and byte [rbx+0x558], 0xfe
        or [rbx+0x558], al
        jmp .cr_done
.write_cr3:
        test eax, 0xfff
        jnz .fault
        cmp rax, [rbx+KHV_RAM_SIZE]
        jae .fault
        mov [rbx+KHV_CR3], rax
        jmp .cr_done
.write_cr4:
        test eax, ~0x6b0              ; PSE, PAE, PGE, OSFXSR, OSXMMEXCPT
        jnz .fault
        test word [rbx+0x4d0], 1 << 10
        jz .shadow_cr4
        test al, 0x20
        jz .fault
        cmp qword [rdi], rax
        jne .fault
        mov [rbx+0x548], rax
        jmp .cr_done
.shadow_cr4:
        mov [rbx+KHV_CR4], rax
        jmp .cr_done
.cr_read:
        cmp word [rsi], 0x200f
        jne .fault
        mov rax, [rbx+KHV_CR3]
        cmp dl, 4
        cmove rax, [rbx+KHV_CR4]
        mov [rdi], rax
.cr_done:
        add qword [rbx+0x578], 3
        jmp .next
.check_msr:
        mov eax, 0x320f               ; RDMSR
        mov edx, 0x300f               ; WRMSR
        test byte [rbx+0x78], 1
        cmovnz eax, edx
        cmp [rsi], ax
        jne .fault
        cmp dword [rbx+KHV_REGS+8], 0x1b      ; IA32_APIC_BASE
        je .guest_apic_base
        cmp dword [rbx+KHV_REGS+8], 0xc0000100 ; FS_BASE
        je .guest_fs_base
        cmp dword [rbx+KHV_REGS+8], 0xc0000101 ; GS_BASE
        je .guest_gs_base
        mov ecx, [rbx+KHV_REGS+8]
        cmp ecx, 0xc0000102           ; KERNEL_GS_BASE
        je .guest_kernel_gs
        sub ecx, 0x174                 ; SYSENTER_CS, ESP, EIP
        cmp ecx, 2
        jbe .guest_sysenter_msr
        mov ecx, [rbx+KHV_REGS+8]
        sub ecx, 0xc0000081           ; STAR, LSTAR, CSTAR, SFMASK
        cmp ecx, 3
        jbe .guest_syscall_msr
        cmp dword [rbx+KHV_REGS+8], KHV_EFER
        jne .unknown_msr
        test byte [rbx+0x78], 1
        jnz .write_efer
        movzx eax, byte [rbx+KHV_LME]
        shl eax, 8
        test word [rbx+0x4d0], 1 << 10
        jz .read_efer
        or eax, 1 << 10
        movzx edx, byte [rbx+0x4d0]
        and edx, 1
        or eax, edx
.read_efer:
        mov [rbx+0x5f8], rax
        mov qword [rbx+KHV_REGS+16], 0
        jmp .cpu_done
.unknown_msr:
        ; Long-mode kernels probe absent MSRs with an exception fixup.
        ; Inject #GP(0) at the faulting instruction without accessing a
        ; host MSR. Keep the early firmware failure behavior.
        test word [rbx+0x4d0], 1 << 10
        jz .fault
        test byte [rbx+0xab], 0x80
        jnz .fault
        mov dword [rbx+0xac], 0
        mov dword [rbx+0xa8], 0x80000b0d
        jmp .next
.write_efer:
        test word [rbx+0x4d0], 1 << 10
        jnz .long_efer
        cmp dword [rbx+KHV_REGS+16], 0
        jne .fault
        mov eax, [rbx+0x5f8]
        test eax, ~(1 << 8)
        jnz .fault
        mov [rbx+KHV_LME], ah
        jmp .cpu_done
.long_efer:
        ; Permit SCE while preserving LME, LMA and the internal SVME bit.
        cmp dword [rbx+KHV_REGS+16], 0
        jne .fault
        mov eax, [rbx+0x5f8]
        and eax, ~1
        cmp eax, 0x500
        jne .fault
        mov al, [rbx+0x5f8]
        and al, 1
        and byte [rbx+0x4d0], ~1
        or [rbx+0x4d0], al
        jmp .cpu_done
.guest_apic_base:
        test word [rbx+0x4d0], 1 << 10
        jz .fault
        test byte [rbx+0x78], 1
        jnz .fault
        mov eax, 0xfee00900            ; fixed xAPIC base, enabled, BSP
        mov [rbx+0x5f8], rax
        mov qword [rbx+KHV_REGS+16], 0
        jmp .cpu_done
.guest_kernel_gs:
        lea rdi, [rbx+0x620]
        jmp .guest_canonical_msr
.guest_sysenter_msr:
        lea rdi, [rbx+0x628+rcx*8]
        test ecx, ecx
        jnz .guest_canonical_msr
        jmp .guest_saved_msr
.guest_syscall_msr:
        ; These save-area fields are switched by VMLOAD and VMSAVE.
        lea rdi, [rbx+0x600+rcx*8]
        cmp ecx, 1
        je .guest_canonical_msr
        cmp ecx, 2
        je .guest_canonical_msr
        xor ecx, ecx
        jmp .guest_saved_msr
.guest_fs_base:
        lea rdi, [rbx+0x448]
        jmp .guest_canonical_msr
.guest_gs_base:
        lea rdi, [rbx+0x458]
.guest_canonical_msr:
        mov ecx, 1
.guest_saved_msr:
        test word [rbx+0x4d0], 1 << 10
        jz .fault
        test byte [rbx+0x78], 1
        jnz .write_saved_msr
        mov rax, [rdi]
        mov edx, eax
        mov [rbx+0x5f8], rdx
        shr rax, 32
        mov [rbx+KHV_REGS+16], rax
        jmp .cpu_done
.write_saved_msr:
        mov edx, [rbx+KHV_REGS+16]
        shl rdx, 32
        mov eax, [rbx+0x5f8]
        or rax, rdx
        test ecx, ecx
        jz .store_saved_msr
        mov rdx, rax
        shl rdx, 16
        sar rdx, 16
        cmp rax, rdx
        jne .fault
.store_saved_msr:
        mov [rdi], rax
        jmp .cpu_done
.long_apic_read:
        ; Read-only xAPIC identification registers. Match the unprefixed
        ; MOV EAX,[RDI+disp32] used by Linux's native APIC accessor.
        test word [rbx+0x412], 0x200
        jz .fault
        bt qword [rbx+0x78], 32       ; final guest physical access
        jnc .fault
        bt qword [rbx+0x78], 33       ; reject guest page-table walks
        jc .fault
        mov eax, 0xfec00000
        cmp [rbx+0x80], rax
        je .ioapic
        add eax, 0x10
        cmp [rbx+0x80], rax
        je .ioapic
        test byte [rbx+0x78], 0x12    ; reject writes and instruction fetches
        jnz .fault
        lea rax, [rcx+6]
        cmp rax, rdi
        ja .fault
        mov eax, [rbx+0x578]
        and eax, 4095
        cmp eax, 4090
        ja .fault
        cmp word [rsi], 0x878b
        jne .fault
        mov eax, 0xfee00020
        cmp [rbx+0x80], rax
        je .long_apic_id
        add eax, 0x10
        cmp [rbx+0x80], rax
        jne .fault
        mov eax, 0x00050014
        jmp .long_apic_done
.long_apic_id:
        xor eax, eax
.long_apic_done:
        mov [rbx+0x5f8], rax
        add qword [rbx+0x578], 6
        jmp .next
.ioapic:
        ; Decode MOV r32,[RAX+disp8] and MOV [RAX+disp8],r32.
        ; The selector also uses the no-displacement form.
        test byte [rbx+0x78], 0x10
        jnz .fault
        mov r8d, [rbx+0x578]
        and r8d, 4095
        cmp r8d, 4092
        ja .fault
        lea rax, [rcx+4]
        cmp rax, rdi
        ja .fault
        xor r8d, r8d
        cmp byte [rsi], 0x44         ; REX.R selects r8d through r15d
        jne .ioapic_opcode
        inc rsi
        mov r8d, 8
.ioapic_opcode:
        mov al, 0x8b
        test byte [rbx+0x78], 2
        jz .ioapic_check_opcode
        mov al, 0x89
.ioapic_check_opcode:
        cmp [rsi], al
        jne .fault
        movzx edx, byte [rsi+1]
        mov eax, edx
        and eax, 0xc7
        mov r9d, 2
        cmp dword [rbx+0x80], 0xfec00000
        jne .ioapic_window
        test eax, eax
        jnz .fault
        lea rdi, [rbx+KHV_IOAPIC_SEL]
        jmp .ioapic_operand
.ioapic_window:
        cmp eax, 0x40
        jne .fault
        cmp byte [rsi+2], 0x10
        jne .fault
        inc r9d
        movzx eax, byte [rbx+KHV_IOAPIC_SEL]
        lea rdi, [rbx+KHV_IOAPIC_ID]
        test eax, eax
        jz .ioapic_operand
        cmp eax, 2
        je .ioapic_operand           ; arbitration ID
        cmp eax, 1
        je .ioapic_version
        sub eax, 0x10
        cmp eax, 48
        jae .fault
        lea rdi, [rbx+KHV_IOAPIC_REDIRECT+rax*4]
        jmp .ioapic_operand
.ioapic_version:
        test byte [rbx+0x78], 2
        jnz .ioapic_retire
        mov eax, 0x00170011          ; version 0x11, 24 inputs
        jmp .ioapic_read
.ioapic_operand:
        test byte [rbx+0x78], 2
        jz .ioapic_load
        call .ioapic_gpr
        mov eax, [rsi]
        lea rcx, [rbx+KHV_IOAPIC_ID]
        cmp rdi, rcx
        jne .ioapic_store
        and eax, 0x0f000000
.ioapic_store:
        mov [rdi], eax
        jmp .ioapic_retire
.ioapic_load:
        mov eax, [rdi]
.ioapic_read:
        call .ioapic_gpr
        mov [rsi], rax
.ioapic_retire:
        cmp r8d, 8
        jne .ioapic_advance
        inc r9d
.ioapic_advance:
        add [rbx+0x578], r9
        jmp .next
.ioapic_gpr:
        shr edx, 3
        and edx, 7
        lea rsi, [rbx+KHV_REGS+48+rdx*8]
        test r8d, r8d
        jnz .ioapic_gpr_done
        lea rsi, [rbx+0x5f8]
        test edx, edx
        jz .ioapic_gpr_done
        lea rsi, [rbx+0x5d8]
        cmp edx, 4
        je .ioapic_gpr_done
        movzx edx, byte [khv_cr_gpr+rdx]
        lea rsi, [rbx+KHV_REGS+rdx*8]
.ioapic_gpr_done:
        ret
.firmware_apic_version:
        ; SeaBIOS uses MOV EAX,moffs32 in its flat 32-bit firmware code.
        ; Keep the APIC page unmapped and handle only this version read.
        lea rax, [rcx+5]
        cmp rax, rdi
        ja .fault
        test word [rbx+0x412], 0x400   ; CS.D: 32-bit operand/address size
        jz .fault
        cmp qword [rbx+0x438], 0      ; DS.base
        jne .fault
        cmp qword [rbx+0x78], 0      ; supervisor read, page absent
        jne .fault
        mov eax, 0xfee00030
        cmp [rbx+0x80], rax
        jne .fault
        cmp byte [rsi], 0xa1
        jne .fault
        cmp [rsi+1], eax
        jne .fault
        mov qword [rbx+0x5f8], 0x00050014 ; integrated APIC, six LVT entries
        add qword [rbx+0x578], 5
        jmp .next
.firmware_cpuid:
        ; SeaBIOS uses unprefixed CPUID. Never expose host CPU features.
        cmp word [rsi], 0xa20f
        jne .fault
        mov eax, [rbx+0x5f8]
        mov qword [rbx+0x5f8], 0
        mov qword [rbx+KHV_REGS], 0
        mov qword [rbx+KHV_REGS+8], 0
        mov qword [rbx+KHV_REGS+16], 0
        test eax, eax
        jz .cpu_vendor
        cmp eax, 0x80000000
        je .cpu_extended
        cmp eax, 0x80000001
        je .cpu_long
        cmp eax, 1
        jne .cpu_done
        mov dword [rbx+0x5f8], 0x600
        ; FPU, MSR, PAE, CX8, CMOV, FXSR, SSE and SSE2.
        mov eax, [khv_basic_edx]
        or eax, 0x07008161
        mov [rbx+KHV_REGS+16], eax
        mov eax, [khv_basic_ecx]
        mov [rbx+KHV_REGS+8], eax
        jmp .cpu_done
.cpu_extended:
        mov dword [rbx+0x5f8], 0x80000001
        jmp .cpu_done
.cpu_long:
        mov dword [rbx+KHV_REGS+16], 1 << 29
        mov eax, [khv_extended_ecx]
        mov [rbx+KHV_REGS+8], eax
        jmp .cpu_done
.cpu_vendor:
        mov dword [rbx+0x5f8], 1
        mov dword [rbx+KHV_REGS], 'Auth'     ; EBX
        mov dword [rbx+KHV_REGS+16], 'enti'  ; EDX
        mov dword [rbx+KHV_REGS+8], 'cAMD'   ; ECX
.cpu_done:
        add qword [rbx+0x578], 2
        jmp .next
.io_fault:
        mov eax, [rbx+0x78]
        shr eax, 16
        add eax, 0x10000
        jmp .finish
.fault:
        movzx eax, word [rbx+0x70]
        add eax, 256
.finish:
        add rsp, 16
        jmp .out

; No scheduler call between CLGI and STGI. With V_INTR_MASKING the
; host IF at VMRUN stays set even if the guest executes CLI. The timer
; therefore ends a CPU-bound slice. Preserve host MSRs and hidden state.
%macro khv_registers 15
%define khv_action %1
%rotate 1
%assign khv_off KHV_REGS
%rep 14
%ifidni khv_action,load
        mov %1, [rax+khv_off]
%else
        mov [rax+khv_off], %1
%endif
%assign khv_off khv_off+8
%rotate 1
%endrep
%endmacro
khv_enter:
        pushfq
        cli
        push rbp
        push r12
        push r13
        push r14
        push r15
        mov ecx, KHV_EFER
        rdmsr
        push rdx
        push rax
        or eax, 1 << 12
        wrmsr
        clgi
        mov ecx, KHV_HSAVE_PA
        rdmsr
        push rdx
        push rax
        lea rax, [rbx+KHV_HSAVE]
        mov rdx, rax
        shr rdx, 32
        wrmsr
        lea rax, [rbx+KHV_HOST]
        vmsave
        mov rax, rbx
        mov byte [rax+0x5c], 1
        fxsave64 [rax+KHV_HOST_FX]
        fxrstor64 [rax+KHV_GUEST_FX]
        vmload
        khv_registers load,rbx,rcx,rdx,rsi,rdi,rbp,r8,r9,r10,r11,r12,r13,r14,r15
        sti
        vmrun
        cli
        mov rax, [khv_active]
        khv_registers save,rbx,rcx,rdx,rsi,rdi,rbp,r8,r9,r10,r11,r12,r13,r14,r15
        fxsave64 [rax+KHV_GUEST_FX]
        fxrstor64 [rax+KHV_HOST_FX]
        vmsave
        add rax, KHV_HOST
        vmload
        mov ecx, KHV_HSAVE_PA
        pop rax
        pop rdx
        wrmsr
        stgi
        mov ecx, KHV_EFER
        pop rax
        pop rdx
        wrmsr
        pop r15
        pop r14
        pop r13
        pop r12
        pop rbp
        popfq
        ret
