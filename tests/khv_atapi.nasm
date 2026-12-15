; Flat 32-bit guest with an ISO 9660 primary volume descriptor at LBA 16.
bits 32
org 0x7c00
        cld
        mov dx, 0x1f7
        mov al, 0xa0
        out dx, al
        mov dx, 0x1f0
        mov esi, packet
        mov ecx, 6
        db 0x26, 0x66, 0xf3, 0x6f     ; ES REP OUTSW as encoded by SeaBIOS
        cmp esi, packet+12
        jne fail
        test ecx, ecx
        jnz fail
        mov edi, 0x9000
        mov eax, 0x12345678
        rep insw                       ; zero count consumes nothing
        cmp edi, 0x9000
        jne fail
        mov ecx, 1024
        rep insw
        cmp eax, 0x12345678
        jne fail
        cmp edi, 0x9800
        jne fail
        test ecx, ecx
        jnz fail
        cmp byte [0x9000], 1
        jne fail
        cmp dword [0x9001], 'CD00'
        jne fail
        cmp byte [0x9005], '1'
        jne fail
        ; Read IDENTIFY backwards, crossing a batch boundary.
        mov dx, 0x1f7
        mov al, 0xa1
        out dx, al
        mov dx, 0x1f0
        mov edi, 0x9900
        mov ecx, 513
        std
        rep insw
        cld
        cmp edi, 0x94fe
        jne fail
        cmp word [0x9900], 0x8580
        jne fail
        mov al, 'P'
        jmp done
fail:   mov al, 'F'
done:   out 0xe9, al
        hlt
packet: db 0x28,0,0,0,0,16,0,0,1,0,0,0
