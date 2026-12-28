; SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
; tk.asm - 測試用：從 INT 16h 讀鍵，收下的字元放進緩衝區，F10 結束 / reads keys, stores the characters, F10 ends
        cpu 386
        org 100h
        jmp     near start

outn    dw      0                       ; 103h：收到的位元組數 / number of bytes received
outp    dw      outb                    ; 105h：緩衝區位址 / buffer address
start:  mov     ah,00h
        int     16h
        cmp     ax,4400h
        je      .done
        or      al,al
        jz      start
        mov     di,[outn]
        mov     [outb+di],al
        inc     word [outn]
        mov     ah,0Eh
        int     10h
        cmp     al,0Dh
        jne     start
        mov     ax,0E0Ah
        int     10h
        jmp     near start
.done:  mov     cx,10
.t:     int     08h
        loop    .t
        mov     ax,4C00h
        int     21h
        align   16
outb:                                   ; 110h
