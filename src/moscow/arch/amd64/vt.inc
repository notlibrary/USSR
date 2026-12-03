; Five local console sessions. The first is the authenticated boot shell.
; Auxiliary Rush tasks inherit the logged-in identity and have their own
; VM bindings, terminal modes, and screens.
VT_COUNT equ 5
VT_CELL_BYTES equ 80 * 25 * 2

; Enable only once the kernel has finished console authentication.
bi_k_vt_enable:
        mov byte [vt_enabled], 1
        xor eax, eax
        jmp bi_int_out

; rax = current task's virtual terminal, or 0 before task setup.
vt_current:
        xor eax, eax
        cmp qword [tasks_on], 0
        je .done
        mov rax, [cur_task]
        mov rax, [rax + TASK.vt]
.done:
        ret

; rax = virtual terminal number -> rax = its saved cells.
vt_cells_at:
        imul rax, VT_CELL_BYTES
        add rax, vt_cells
        ret

; Copy live text/ANSI state into or out of a terminal slot.
; rax = terminal number, edx = 0 save, nonzero restore.
vt_state_copy:
        push rax
        push rcx
        push rsi
        push rdi
        imul rax, VT_STATE_BYTES
        lea rdi, [vt_states + rax]
        mov esi, vga_row
        test edx, edx
        jz .copy
        xchg rsi, rdi
.copy:
        mov ecx, VT_STATE_BYTES / 8
        rep movsq
        pop rdi
        pop rsi
        pop rcx
        pop rax
        ret

; edi = target. Invoked by the regular input poll with registers saved.
vt_select:
        cmp byte [vt_enabled], 0
        je .done
        cmp qword [tasks_on], 0
        je .done
        push r12
        mov r12d, edi
        test edi, edi
        jz .existing
        mov rax, [vt_owner + r12 * 8]
        test rax, rax
        jz .spawn
        call task_by_id
        test rax, rax
        jz .spawn
        cmp qword [rax + TASK.state], TS_ZOMBIE
        jne .existing
        cmp rax, [cur_task]
        je .out
        call task_reap
        mov qword [rax + TASK.state], TS_FREE
.spawn:
        mov esi, vt_rush
        mov ecx, 7
        call find_file
        test rax, rax
        jz .out
        mov rsi, rax
        mov edi, vt_no_args
        mov ecx, vt_name
        call task_spawn
        test rax, rax
        js .out
        mov [vt_owner + r12 * 8], rax
        call task_by_id
        mov [rax + TASK.vt], r12
        mov rax, r12
        call vt_cells_at
        mov rdi, rax
        mov ecx, 80 * 25
        mov ax, 0x0720
        rep stosw
        imul rdi, r12, VT_STATE_BYTES
        add rdi, vt_states
        mov ecx, VT_STATE_BYTES / 8
        xor eax, eax
        rep stosq
        mov qword [rdi - VT_STATE_BYTES + vga_attr - vga_row], 7
        mov qword [rdi - VT_STATE_BYTES + vga_base - vga_row], 7
.existing:
        cmp r12d, [vt_active]
        je .out
.switch:
        pushfq
        cli
        mov eax, [vt_active]
        cmp eax, r12d
        je .restore
        xor edx, edx
        call vt_state_copy
        call vt_cells_at
        mov rdi, rax
        mov rsi, [vga_mem]
        mov ecx, 80 * 25
        rep movsw
.restore:
        mov [vt_active], r12d
        mov rax, r12
        mov edx, 1
        call vt_state_copy
        call vt_cells_at
        mov rsi, rax
        mov rdi, [vga_mem]
        mov ecx, 80 * 25
        rep movsw
        mov qword [kq_head], 0
        mov qword [kq_tail], 0
        call vga_cursor
        mov qword [fb_all], 1
        call fbcon_sync
        popfq
.out:
        pop r12
.done:
        ret

; Render one byte on the calling task's screen. Inactive updates use
; its saved cells and state while interrupts are disabled.
vt_putc:
        push rax
        call vt_current
        cmp eax, [vt_active]
        jne .background
        pop rax
        jmp vga_putc
.background:
        cmp qword [gui_on], 0
        jne .skip
        pushfq
        cli
        push rdx
        push rbx
        mov rbx, rax
        push qword [vga_mem]
        mov eax, [vt_active]
        xor edx, edx
        call vt_state_copy
        mov rax, rbx
        mov edx, 1
        call vt_state_copy
        call vt_cells_at
        mov [vga_mem], rax
        mov byte [vt_offscreen], 1
        mov rax, [rsp + 32]
        call vga_putc
        mov byte [vt_offscreen], 0
        mov rax, rbx
        xor edx, edx
        call vt_state_copy
        mov eax, [vt_active]
        mov edx, 1
        call vt_state_copy
        pop qword [vga_mem]
        pop rbx
        pop rdx
        popfq
.skip:
        pop rax
        ret
; ZF set when the active console is in cooked mode.
vt_raw_mode:
        push rax
        mov eax, [vt_active]
        mov rax, [vt_owner + rax * 8]
        cmp dword [vt_active], 0
        cmove rax, [fg_id]
        cmp qword [tasks_on], 0
        je .current
        call task_by_id
        test rax, rax
        jz .done
        cmp rax, [cur_task]
        je .current
        cmp qword [rax + TASK.vars + TVI_TERM_RAW * 8], 0
        jmp .done
.current:
        cmp qword [term_raw], 0
.done:
        pop rax
        ret

vt_no_args: dq 0, 0, 0
vt_name: dq 7
vt_rush: db "rush.ru", 0
