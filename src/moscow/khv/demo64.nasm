; The REX prefix distinguishes this instruction from legacy mode.
bits 64
org 0x7c00
    mov r8, 0x123456789abcdef0
    shr r8, 56
    cmp r8b, 0x12
    jne done
    mov dx, 0x3f8
    lea rsi, [rel greeting]
next:
    lodsb
    test al, al
    jz done
    out dx, al
    jmp next
done:
    hlt
greeting: db 'KHV long mode',10,0
