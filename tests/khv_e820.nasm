; El Torito no-emulation boot image. Print SeaBIOS E820 entries to 0xe9.
; Lines contain base low/high, length low/high and type as hex dwords.
bits 16
org 0x7c00
        xor ax,ax
        mov ds,ax
        mov es,ax
        mov ss,ax
        mov sp,0x7c00
        xor ebx,ebx
.next:
        mov di,0x7000
        mov eax,0xe820
        mov edx,0x534d4150
        mov ecx,20
        int 0x15
        jc .done
        cmp eax,0x534d4150
        jne .done
        mov si,di
        mov cx,5
.fields:
        lodsd
        push cx
        mov cx,8
.hex:
        rol eax,4
        push eax
        and al,15
        add al,'0'
        cmp al,'9'
jbe .emit
        add al,7
.emit:
        out 0xe9,al
        pop eax
        loop .hex
        mov al,' '
        out 0xe9,al
        pop cx
        loop .fields
        mov al,10
        out 0xe9,al
        test ebx,ebx
        jnz .next
.done:
        cli
        hlt
times 2048-($-$$) db 0
