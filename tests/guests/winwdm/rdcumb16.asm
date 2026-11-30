; rdcumb16.asm - the prepared NT Setup disk's MBR (design record 0056).
; Assemble with NASM -f bin. ntsetusb.py embeds these bytes.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

        cpu     8086
        bits    16
        org     0600h

start:
        cli
        xor     ax, ax
        mov     ss, ax
        mov     sp, 7C00h
        mov     ds, ax
        mov     es, ax
        cld
        ; Copy the partition table too, for DS:SI at the handoff.
        mov     si, 7C00h
        mov     di, 0600h
        mov     cx, 256
        rep     movsw
        jmp     0000h:relocated

relocated:
        sti
        mov     [drive], dl
        mov     si, 0600h + 446
        mov     cx, 4
.scan:
        cmp     byte [si], 80h
        je      .active
        add     si, 16
        loop    .scan
        jmp     failure
.active:
        mov     [entry], si
        mov     bx, 55AAh
        mov     ah, 41h
        push    ds
        stc
        int     13h
        pop     ds
        jc      chs_read
        cmp     bx, 0AA55h
        jne     chs_read
        test    cl, 1
        jz      chs_read

        mov     si, [entry]
        mov     ax, [si + 8]
        mov     [packet_lba], ax
        mov     ax, [si + 10]
        mov     [packet_lba + 2], ax
        mov     si, packet
        mov     dl, [drive]
        mov     ah, 42h
        push    ds
        stc
        int     13h
        pop     ds
        jnc     loaded

chs_read:
        mov     si, [entry]
        mov     dh, [si + 1]
        mov     cx, [si + 2]
        mov     dl, [drive]
        xor     ax, ax
        mov     es, ax
        mov     bx, 7C00h
        mov     ax, 0201h
        push    ds
        stc
        int     13h
        pop     ds
        jc      failure

loaded:
        cmp     word [7DFEh], 0AA55h
        jne     failure
        xor     ax, ax
        mov     es, ax
        mov     si, [entry]
        mov     dl, [drive]
        cld
        sti
        jmp     0000h:7C00h

failure:
        mov     si, message
.print:
        cld
        lodsb
        test    al, al
        jz      .halt
        mov     ah, 0Eh
        mov     bx, 0007h
        push    ds
        push    si
        int     10h
        pop     si
        pop     ds
        jmp     .print
.halt:
        cli
        hlt
        jmp     .halt

drive:  db      0
entry:  dw      0
message: db     'MBR boot error', 13, 10, 0

        align   4, db 0
packet: db      16, 0
        dw      1, 7C00h, 0
packet_lba:
        dq      0
