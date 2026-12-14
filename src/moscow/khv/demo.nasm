; Standalone 32-bit protected-mode serial guest. Echo keys until Escape.
bits 32
org 0x7c00
    cld
    mov esi, greeting
    mov dx, 0x3f8
.say:
    lodsb
    test al, al
    jz .poll
    out dx, al
    jmp .say
.poll:
    mov dx, 0x3fd
    in al, dx
    test al, 1
    jz .poll
    mov dx, 0x3f8
    in al, dx
    cmp al, 27
    je .done
    out dx, al
    jmp .poll
.done:
    hlt
greeting: db 'Hello from the KHV guest!',10,'Serial echo ready.',10,0
