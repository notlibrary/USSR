; BIOS splash and command prompt. Returns only to continue boot.
bits 16
boot_menu:
.splash:
        mov si, splash_default
        cmp byte [boot_art], 0
        je .show
        mov si, splash_minimal
.show:
        call bios_print
        mov si, splash_hint
        call bios_print
        movzx ax, byte [boot_timeout]
        imul ax, 182
        add ax, 9
        xor dx, dx
        mov cx, 10
        div cx
        mov di, ax
        xor ah, ah
        int 0x1a                       ; ticks since midnight, CX:DX
        mov [boot_tick], dx
        mov [boot_tick + 2], cx
.wait:
        mov ah, 1
        int 0x16
        jz .clock
        xor ah, ah
        int 0x16
        cmp al, ' '
        je .menu
.clock:
        xor ah, ah
        int 0x1a
        movzx eax, cx
        shl eax, 16
        mov ax, dx
        sub eax, [boot_tick]
        jnc .elapsed
        add eax, 0x1800b0               ; BIOS ticks per day
.elapsed:
        movzx edx, di
        cmp eax, edx
        jae .normal
        hlt
        jmp .wait
.menu:
        mov si, boot_choices
        call bios_print
.select:
        xor ah, ah
        int 0x16
        cmp al, '1'
        je .normal
        cmp al, '2'
        je .single
        cmp al, '3'
        je .reboot
        cmp al, '4'
        je .prompt
        cmp al, 27
        jne .select
.prompt:
        mov si, boot_prompt
        call bios_print
        xor bx, bx
.read:
        xor ah, ah
        push bx
        int 0x16
        pop bx
        cmp al, 13
        je .command
        cmp al, 8
        je .backspace
        cmp al, 32
        jb .read
        cmp al, 126
        ja .read
        cmp bx, 31
        jae .read
        mov [boot_line + bx], al
        inc bx
        mov [boot_echo], al
        mov si, boot_echo
        call bios_print
        jmp .read
.backspace:
        test bx, bx
        jz .read
        dec bx
        mov si, boot_erase
        call bios_print
        jmp .read
.command:
        mov byte [boot_line + bx], 0
        mov si, boot_newline
        call bios_print
%macro BOOT_MATCH 2
        mov si, boot_line
        mov di, %1
        call boot_equal
        je %2
%endmacro
        BOOT_MATCH cmd_boot, .normal
        BOOT_MATCH cmd_single, .single
        BOOT_MATCH cmd_reboot, .reboot
        BOOT_MATCH cmd_menu, .menu
        BOOT_MATCH cmd_splash, .splash
        BOOT_MATCH cmd_help, .help
        BOOT_MATCH cmd_default, .art_default
        BOOT_MATCH cmd_minimal, .art_minimal
        cmp dword [boot_line], 'time'
        jne .unknown
        cmp dword [boot_line + 4], 'out '
        jne .unknown
        mov si, boot_line + 8
        xor bx, bx
        xor cx, cx
.digit:
        lodsb
        test al, al
        jz .timeout
        inc cx
        cmp cx, 2
        ja .unknown
        sub al, '0'
        cmp al, 9
        ja .unknown
        movzx ax, al
        imul bx, 10
        add bx, ax
        jmp .digit
.timeout:
        jcxz .unknown
        cmp bx, 60
        ja .unknown
        mov [boot_timeout], bl
        jmp .saved
.art_default:
        mov byte [boot_art], 0
        jmp .saved
.art_minimal:
        mov byte [boot_art], 1
.saved:
        mov si, boot_saved
        jmp .message
.help:
        mov si, boot_help
        jmp .message
.unknown:
        cmp byte [boot_line], 0
        je .prompt
        mov si, boot_invalid
.message:
        call bios_print
        jmp .prompt
.single:
        mov dword [BOOTINFO + BI_SINGLE_USER], 1
.normal:
        ret
.reboot:
        mov word [0x472], 0x1234
        jmp 0xffff:0

; ZF if the two NUL-terminated commands match.
boot_equal:
.next:
        lodsb
        scasb
        jne .done
        test al, al
        jnz .next
.done:
        ret

boot_timeout: db 5
boot_art: db 0
boot_tick: dd 0
boot_line: times 32 db 0
boot_echo: db 0, 0
boot_erase: db 8, ' ', 8, 0
boot_newline: db 13, 10, 0
splash_minimal: db 13, 10, "=== Moscow ===", 13, 10, 0
splash_hint: db "Press Space for the boot menu.", 13, 10, 0
boot_choices:
        db 13, 10, "1. Continue boot", 13, 10
        db "2. Boot in single-user mode", 13, 10
        db "3. Reboot", 13, 10
        db "4. Escape to bootloader prompt", 13, 10, 0
boot_prompt: db "boot> ", 0
boot_help:
        db "boot, single, reboot, menu, splash", 13, 10
        db "timeout 0..60, art default, art minimal", 13, 10, 0
boot_saved: db "Saved for this boot. Type splash to try it.", 13, 10, 0
boot_invalid: db "Unknown command or invalid value. Type help.", 13, 10, 0
cmd_boot: db "boot", 0
cmd_single: db "single", 0
cmd_reboot: db "reboot", 0
cmd_menu: db "menu", 0
cmd_splash: db "splash", 0
cmd_help: db "help", 0
cmd_default: db "art default", 0
cmd_minimal: db "art minimal", 0
splash_default:
        db 13, 10
        db "       /\      /\", 13, 10
        db "     <~  ~>  <~  ~>", 13, 10
        db "      |/\|    |/\|", 13, 10
        db "       /\      /\", 13, 10
        db "      #  \    /`-\", 13, 10
        db "     / ###\  /`--_\", 13, 10
        db "   ,#     ##.`---__`.", 13, 10
        db "  /  ####    \--__ ~ \", 13, 10
        db "  #      #####__  ~~~~|", 13, 10
        db "  \#####     /  ~~~~~/", 13, 10
        db "   `_____#####_~~---_'", 13, 10
        db 13, 10
        db " __  __  _____ _____", 13, 10
        db "|  \/  |/ ____|  __ \", 13, 10
        db "| \  / | (___ | |  | |", 13, 10
        db "| |\/| |\___ \| |  | |", 13, 10
        db "| |  | |____) | |__| |", 13, 10
        db "|_|  |_|_____/|_____/", 13, 10
        db 0
