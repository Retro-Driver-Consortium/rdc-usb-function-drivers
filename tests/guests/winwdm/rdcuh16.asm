; rdcuh16.asm - the DOS program of the class guest rig on Windows 95
; (tests/guests/winwdm/README.md). Test code only. An MS-DOS .COM program,
; assembled with NASM (build-rdcuh16.cmd), run by the rig in a Windows 95
; MS-DOS box. It writes what the box's BIOS and mouse driver give it to the
; debug console, port 0xE9, one line at a time, each line starting "HD ":
; an MS-DOS box may write a port no virtual device traps.
;
;   rdcuh16 k   HD START K, then for each key INT 16h function 10h gives:
;               HD K sc=SS ch=CC f=FFFF (the scan code, the character, E0
;               for a grey key, and INT 16h function 12h's shift flags);
;               HD END after Esc
;   rdcuh16 m   HD START M; INT 33h function 0: HD M0 ax=AAAA bx=BBBB (FFFF
;               a driver there, BX its buttons); function 24h: HD M24
;               ax=AAAA bx=BBBB cx=CCCC (BX the version, CH the type, CL the
;               interrupt); then, until Esc, at each change HD MS b=BB
;               x=XXXX y=YYYY mx=MMMM my=NNNN (function 3's buttons and
;               position, the sums of function 0Bh's motion counters), and
;               HD K for each key as above; HD END after Esc
;
; All numbers are hex.
; Its design is record 0048.
;
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

        cpu     8086
        org     100h

start:
        mov     si, 81h
.skip:  lodsb
        cmp     al, ' '
        je      .skip
        cmp     al, 9
        je      .skip
        or      al, 20h
        cmp     al, 'k'
        je      keys
        cmp     al, 'm'
        je      mouse
        mov     si, sUsage
        call    puts
        mov     ax, 4C02h
        int     21h

; ---- keys --------------------------------------------------------------------

keys:
        mov     si, sStartK
        call    puts
.next:  mov     ah, 10h
        int     16h
        call    putkey
        cmp     ah, 01h
        jne     .next
        jmp     finish

; one key in AX (AH the scan code, AL the character): HD K line
putkey:
        push    ax
        mov     [kAx], ax
        mov     ah, 12h
        int     16h
        mov     [kFl], ax
        mov     si, sK
        call    puts
        mov     al, [kAx + 1]
        call    hex8
        mov     si, sCh
        call    puts
        mov     al, [kAx]
        call    hex8
        mov     si, sF
        call    puts
        mov     ax, [kFl]
        call    hex16
        call    crlf
        pop     ax
        ret

finish:
        mov     si, sEnd
        call    puts
        mov     ax, 4C00h
        int     21h

; ---- mouse -------------------------------------------------------------------

mouse:
        mov     si, sStartM
        call    puts
        xor     ax, ax
        int     33h
        push    bx
        push    ax
        mov     si, sM0
        call    puts
        pop     ax
        call    hex16
        mov     si, sBx
        call    puts
        pop     ax
        call    hex16
        call    crlf
        mov     ax, 24h
        xor     bx, bx
        xor     cx, cx
        int     33h
        push    cx
        push    bx
        push    ax
        mov     si, sM24
        call    puts
        pop     ax
        call    hex16
        mov     si, sBx
        call    puts
        pop     ax
        call    hex16
        mov     si, sCx
        call    puts
        pop     ax
        call    hex16
        call    crlf
        mov     ax, 0Bh                 ; the counters read once, so the sums start at 0
        int     33h
.poll:  mov     ax, 0Bh
        int     33h
        add     [mX], cx
        add     [mY], dx
        mov     ax, 3
        int     33h
        cmp     bx, [lB]
        jne     .show
        cmp     cx, [lX]
        jne     .show
        cmp     dx, [lY]
        jne     .show
        mov     ax, [mX]
        cmp     ax, [lMx]
        jne     .show
        mov     ax, [mY]
        cmp     ax, [lMy]
        jne     .show
        jmp     .key
.show:  mov     [lB], bx
        mov     [lX], cx
        mov     [lY], dx
        mov     ax, [mX]
        mov     [lMx], ax
        mov     ax, [mY]
        mov     [lMy], ax
        mov     si, sMs
        call    puts
        mov     al, [lB]
        call    hex8
        mov     si, sX
        call    puts
        mov     ax, [lX]
        call    hex16
        mov     si, sY
        call    puts
        mov     ax, [lY]
        call    hex16
        mov     si, sMx
        call    puts
        mov     ax, [lMx]
        call    hex16
        mov     si, sMy
        call    puts
        mov     ax, [lMy]
        call    hex16
        call    crlf
.key:   mov     ah, 11h
        int     16h
        jz      .idle
        mov     ah, 10h
        int     16h
        call    putkey
        cmp     ah, 01h
        je      finish
.idle:  mov     ax, 1680h               ; the time slice given back to Windows
        int     2Fh
        jmp     .poll

; ---- output ------------------------------------------------------------------

; the string at SI, ending in 0, to port 0xE9
puts:
        push    ax
        push    dx
        mov     dx, 0E9h
.c:     lodsb
        or      al, al
        jz      .e
        out     dx, al
        jmp     .c
.e:     pop     dx
        pop     ax
        ret

crlf:
        mov     si, sCrlf
        jmp     puts

; AL as two hex digits
hex8:
        push    ax
        push    cx
        push    dx
        mov     dx, 0E9h
        mov     ah, al
        mov     cl, 4
        shr     al, cl
        call    .d
        mov     al, ah
        and     al, 0Fh
        call    .d
        pop     dx
        pop     cx
        pop     ax
        ret
.d:     add     al, '0'
        cmp     al, '9'
        jbe     .o
        add     al, 'a' - '9' - 1
.o:     out     dx, al
        ret

; AX as four hex digits
hex16:
        push    ax
        mov     al, ah
        call    hex8
        pop     ax
        jmp     hex8

sUsage  db      "HD USAGE rdcuh16 k|m", 13, 10, 0
sStartK db      "HD START K", 13, 10, 0
sStartM db      "HD START M", 13, 10, 0
sEnd    db      "HD END", 13, 10, 0
sK      db      "HD K sc=", 0
sCh     db      " ch=", 0
sF      db      " f=", 0
sM0     db      "HD M0 ax=", 0
sM24    db      "HD M24 ax=", 0
sBx     db      " bx=", 0
sCx     db      " cx=", 0
sMs     db      "HD MS b=", 0
sX      db      " x=", 0
sY      db      " y=", 0
sMx     db      " mx=", 0
sMy     db      " my=", 0
sCrlf   db      13, 10, 0

kAx     dw      0
kFl     dw      0
mX      dw      0
mY      dw      0
lB      dw      0FFFFh
lX      dw      0
lY      dw      0
lMx     dw      0
lMy     dw      0
