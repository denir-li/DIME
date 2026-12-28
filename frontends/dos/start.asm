; ===========================================================================
;  SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
;  start.asm - DOSIME 3（DIME 的 DOS 前端）的組合語言部分
;  assembly layer of DOSIME 3, the DOS frontend of DIME.
;  由 DOSIME 2.3 的 start.asm 修改（作者相同，改用 DIME 的授權）。
;  nasm -f obj；與 dosres.c、dosinit.c、doskey.c 和 DIME 一起由 wlink 連結成
;  raw binary（.COM，起始位移 100h）。
;  Adapted from DOSIME 2.3's start.asm by the same author, under DIME's licence.  Built with
;  nasm -f obj and linked by wlink with the C files and DIME into a raw .COM image at 100h.
;
;  【為什麼還需要組合語言 / why some assembly remains】
;  - 中斷進入點：要切換到自己的堆疊（C 程式假設 SS = DS），偷看鍵（AH=01h/11h）
;    要改寫堆疊上的 FLAGS，API 要用 ES:DI/CX 等暫存器回傳。
;    Interrupt entries: switch to our own stack (C assumes SS = DS), patch the
;    FLAGS image for peeks, return API results in ES:DI/CX.
;  - 遠程呼叫原 INT 16h／INT 10h 與 XMS 驅動程式。Far calls to the old
;    handlers and to the XMS driver.
;  - 段落配置：常駐的程式碼與資料在前，只在載入時用到的 INIT 段落放最後，
;    TSR 時整個丟掉（常駐大小 = resend 的位移）。
;    Segment layout: resident code and data first, the INIT segments last;
;    the TSR keeps everything up to resend.
;
;  段落順序（見 Makefile 的 wlink order 指令）/ segment order:
;    BEGTEXT  _TEXT  |  CONST CONST2 _DATA  |  _BSS  STACKSEG(resend)  |  INIT_TEXT INIT_DATA
;    程式進入 / C 常駐程式碼 | 常駐資料 | 常駐未初始化資料、中斷用堆疊 | 載入時才用
;    entry, resident C code | resident data | resident BSS, interrupt stack | load time only
;
;  OpenWatcom 命名：C 函式 foo -> foo_（參數用暫存器 AX、DX、BX、CX），
;  C 變數 foo -> _foo。OpenWatcom names: function foo_ (args in AX, DX, BX,
;  CX), variable _foo.
; ===========================================================================
        cpu     386
%ifndef DOS_CTX_BYTES
%define DOS_CTX_BYTES 18048                     ; >= dime_ctx_size()（dosinit.c 會檢查 / checked there）
%endif

group DGROUP BEGTEXT _TEXT CONST CONST2 _DATA _BSS STACKSEG CTXSEG INIT_TEXT INIT_DATA
segment BEGTEXT  class=CODE use16
segment _TEXT    class=CODE use16
segment CONST    class=DATA use16
segment CONST2   class=DATA use16
segment _DATA    class=DATA use16
segment _BSS     class=BSS  use16
segment STACKSEG class=BSS  use16
segment CTXSEG   class=BSS  use16
segment INIT_TEXT class=INIT use16
segment INIT_DATA class=INIT use16

extern  c_read_, c_peek_, c_unhook_, c_redraw_, c_usrread_, init_main_
extern  _ubuf

; ---------------------------------------------------------------------------
segment BEGTEXT
..start:
        jmp     init_main_                      ; 位移 100h：跳到載入程式 / entry

; ---------------------------------------------------------------------------
segment _DATA
global  _old16, _old10, _xmsdrv, _pspseg
_old16  dd      0                               ; 原 INT 16h / old INT 16h
_old10  dd      0                               ; 原 INT 10h（Windows 模式）/ old INT 10h (Windows mode)
_xmsdrv dd      0                               ; XMS 驅動進入點 / XMS entry
_pspseg dw      0                               ; 常駐段 = PSP / our segment
in_isr  db      0                               ; 重入保護 / re-entry guard
sav_ss  dw      0                               ; 被中斷的程式的堆疊 / stack of the interrupted program
sav_sp  dw      0

; ---------------------------------------------------------------------------
segment _TEXT

; ---- 切換到自己的堆疊 / switch to our own stack ----------------------------
; 呼叫前 BX 可用；之後 DS=ES=SS=CS、SP=isr_top、DF=0。
; Destroys BX; afterwards DS=ES=SS=CS, SP=isr_top and DF=0.
%macro  OWNSTACK 0
        mov     [cs:sav_ss],ss
        mov     [cs:sav_sp],sp
        mov     bx,cs
        mov     ss,bx
        mov     sp,isr_top
        mov     ds,bx
        mov     es,bx
        cld
%endmacro
%macro  OLDSTACK 0
        mov     ss,[cs:sav_ss]
        mov     sp,[cs:sav_sp]
%endmacro

; ===================== INT 16h =============================================
; AX=4449h 'DI'：API；AH=00h/10h 讀鍵；AH=01h/11h 偷看；其他交給 BIOS。
; 正在服務中（in_isr）時一律交給 BIOS（不會發生，只是保險）。
; AX=4449h 'DI' is our API; AH=00h/10h reads a key, AH=01h/11h peeks, the rest goes to the BIOS.
; So does everything while a call is in progress (in_isr), purely as a safeguard.
global  _new16_off
_new16_off:
new16:  cmp     byte [cs:in_isr],0
        jne     .chain
        cmp     ax,4449h
        je      api
        cmp     ah,00h
        je      rd
        cmp     ah,10h
        je      rd
        cmp     ah,01h
        je      pk
        cmp     ah,11h
        je      pk
.chain: jmp     far [cs:_old16]

; ---- 讀鍵 / read: AX = c_read(AX) ----
rd:     push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ds
        push    es
        mov     byte [cs:in_isr],1
        OWNSTACK
        call    c_read_                         ; AX 進、AX 出 / AX in, AX out
        OLDSTACK
        mov     byte [cs:in_isr],0
        pop     es
        pop     ds
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        iret

; ---- 偷看 / peek: DX:AX = c_peek(AX)；DX=0 沒有鍵 -> ZF=1 ----
; 用 iret 返回，所以要改堆疊上的 FLAGS（[bp+6]）。
; DX=0 means no key, reported as ZF=1.  iret restores the flags, so their copy on the stack
; ([bp+6]) is what has to be changed.
pk:     push    bp
        mov     bp,sp
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    ds
        push    es
        mov     byte [cs:in_isr],1
        OWNSTACK
        call    c_peek_
        OLDSTACK
        mov     byte [cs:in_isr],0
        or      dx,dx
        jz      .none
        and     byte [bp+6],0BFh                ; ZF=0：有鍵 / key available
        jmp     .out
.none:  or      byte [bp+6],40h                 ; ZF=1：沒有鍵 / no key
.out:   pop     es
        pop     ds
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        pop     bp
        iret

; ---- API ----
;   BX=0    安裝檢查 -> AX=6469h 'di', BX=常駐段
;   BX='R?' 學習表 CX = 位移 -> CX 位元組數（0 = 讀完）、ES:DI 資料（最多 128 位元組）
;   BX='U?' 卸載 -> AX=0 成功（ES=常駐 PSP），AX=1 無法卸載
;   BX=0    installation check -> AX=6469h 'di', BX = resident segment
;   BX='R?' user dictionary from offset CX -> CX = byte count (0 = done), ES:DI = data, at most 128
;   BX='U?' unload -> AX=0 done (ES = resident PSP), AX=1 cannot unload
api:    cmp     bx,'U?'
        je      .unl
        cmp     bx,'R?'
        je      .usr
        mov     ax,6469h
        mov     bx,cs
        iret
.usr:   push    bx
        push    dx
        push    si
        push    bp
        push    ds
        mov     byte [cs:in_isr],1
        mov     ax,cx                           ; 參數：位移 / offset
        OWNSTACK
        call    c_usrread_
        OLDSTACK
        mov     byte [cs:in_isr],0
        mov     cx,ax
        push    cs
        pop     es
        mov     di,_ubuf
        pop     ds
        pop     bp
        pop     si
        pop     dx
        pop     bx
        iret
.unl:   push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ds
        mov     byte [cs:in_isr],1
        OWNSTACK
        call    c_unhook_
        OLDSTACK
        mov     byte [cs:in_isr],0
        pop     ds
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        or      ax,ax
        jnz     .r
        mov     es,[cs:_pspseg]
.r:     iret

; ===================== INT 10h（只在 Windows 模式攔截）======================
; AH=00h（設定模式）或 11h（載入字型）會把畫面改回 25 列並清掉第 26 列：
; 先交給 BIOS，再重畫第 26 列（draw_bar 內會重設成 26 列）。
; Hooked in Windows mode only.  Setting a mode (AH=00h) or loading a font (11h) returns to 25 rows and
; wipes row 26: let the BIOS do it, then redraw (draw_bar sets 26 rows again).
global  _new10_off
_new10_off:
new10:  cmp     ah,00h
        je      .re
        cmp     ah,11h
        je      .re
        jmp     far [cs:_old10]
.re:    pushf
        call    far [cs:_old10]
        cmp     byte [cs:in_isr],0
        jne     .x
        pusha
        push    ds
        push    es
        mov     byte [cs:in_isr],1
        OWNSTACK
        call    c_redraw_
        OLDSTACK
        mov     byte [cs:in_isr],0
        pop     es
        pop     ds
        popa
.x:     iret

; ===================== 給 C 用的小常式 / helpers for C ======================
; u32 bios_key(u16 fn)：以 AH=fn 呼叫原 INT 16h；DX = 1 有鍵（ZF=0），AX = 鍵。
; Calls the old INT 16h; DX = 1 when there is a key (ZF=0), AX = the key.
global  bios_key_
bios_key_:
        pushf
        call    far [cs:_old16]
        mov     dx,0                            ; mov 不影響旗標 / keeps flags
        jz      .z
        inc     dx
.z:     ret

; u16 xms_move(XMove *m)：XMS 功能 0Bh（DS:SI = 搬移結構）/ XMS function 0Bh, DS:SI = move structure
global  xms_move_
xms_move_:
        mov     ah,0Bh
        call    far [cs:_xmsdrv]
        ret

; u32 xms_call(u16 ax, u16 dx)：其他 XMS 功能，回傳 DX:AX / any other XMS function
global  xms_call_
xms_call_:
        call    far [cs:_xmsdrv]
        ret

; ---------------------------------------------------------------------------
; 中斷用堆疊，緊接在常駐資料之後；resend 之後的東西在 TSR 時丟掉。
; Interrupt stack right after the resident data; everything past resend is
; dropped when going resident.
segment STACKSEG
        resb    1280                            ; 最深用量由 tests/difftest.py --dos3 量測 / peak use is measured there
isr_top:
global  _resend
_resend:

; DIME 的 ctx 與 arena：放在常駐區最後，常駐時只保留用到的部分
; （dime_mem_used），後面和 INIT 段一起丟掉。
; The DIME context and arena go last; only dime_mem_used() bytes stay.
segment CTXSEG
global  _ctxmem
_ctxmem resb    DOS_CTX_BYTES

; ===================== 載入時用的組合語言 / load-time helpers ===============
segment INIT_TEXT
; 這些只在載入（暫時程式）時使用，不常駐。Used by dosinit.c only.

; u16 dos_int21(u16 ax, u16 dx, u16 bx, u16 cx)（OpenWatcom 參數順序 AX DX BX CX）：一般 INT 21h；CF=1 時回傳 FFFFh
; （此時錯誤碼在 _dos_err）。Generic INT 21h; returns FFFFh on carry.
global  dos_int21_, _dos_err, _r_bx, _r_cx, _r_dx, _r_es, _r_di
dos_int21_:
        int     21h
        mov     [_r_bx],bx
        mov     [_r_cx],cx
        mov     [_r_dx],dx
        mov     [_r_es],es
        push    ds
        pop     es
        jnc     .ok
        mov     [_dos_err],ax
        mov     ax,0FFFFh
.ok:    ret

; u16 bios_int(u16 intno, u16 ax, u16 bx, u16 cx)：INT 10h/16h/2Fh，
; 結果暫存器存到 _r_bx/_r_cx/_r_dx/_r_es/_r_di。intno 只能是 10h、16h、2Fh。
; Calls INT 10h, 16h or 2Fh, no others, and saves the resulting registers in _r_*.
global  bios_int_
bios_int_:
        push    si
        push    di
        mov     si,ax                           ; intno
        mov     ax,dx                           ; 參數 2 = AX / second argument
        mov     dx,0
        mov     di,0
        cmp     si,10h
        je      .i10
        cmp     si,16h
        je      .i16
        int     2Fh
        jmp     .st
.i10:   int     10h
        jmp     .st
.i16:   int     16h
.st:    mov     [cs:_r_bx],bx
        mov     [cs:_r_cx],cx
        mov     [cs:_r_dx],dx
        mov     [cs:_r_es],es
        mov     [cs:_r_di],di
        push    cs
        pop     es
        pop     di
        pop     si
        ret

; u16 dos_write_far(u16 handle, u16 seg, u16 off, u16 n)：從 seg:off 寫檔 / write to a file from seg:off
global  dos_write_far_
dos_write_far_:
        push    ds
        push    si
        mov     si,cx                           ; n
        mov     ds,dx                           ; seg
        mov     dx,bx                           ; off
        mov     bx,ax                           ; handle
        mov     cx,si
        mov     ah,40h
        int     21h
        jnc     .ok
        mov     ax,0FFFFh
.ok:    pop     si
        pop     ds
        ret

; void dos_free(u16 seg)：釋放記憶體區塊 / free a memory block (AH=49h)
global  dos_free_
dos_free_:
        push    es
        mov     es,ax
        mov     ah,49h
        int     21h
        pop     es
        ret

; void dos_keep(u16 paragraphs)：常駐並結束 / terminate and stay resident
global  dos_keep_
dos_keep_:
        mov     dx,ax
        mov     ax,3100h
        int     21h

; void dos_exit(u16 code)：結束程式 / end the program
global  dos_exit_
dos_exit_:
        mov     ah,4Ch
        int     21h

segment INIT_DATA
_dos_err dw     0
_r_bx   dw      0
_r_cx   dw      0
_r_dx   dw      0
_r_es   dw      0
_r_di   dw      0

; ---- 載入時用的訊息與緩衝區（不常駐）/ load-time messages and buffers ----
global  _msg_hello, _msg_inst, _msg_disp, _msg_text, _msg_win, _msg_ok, _msg_ok2
global  _msg_xms, _msg_open, _msg_bad, _msg_xalloc, _msg_usr, _msg_cp
global  _msg_saved, _msg_nosv, _msg_notin, _msg_cant, _msg_unl
global  _msg_tab, _msg_tabfull, _msg_noeng, _msg_conv, _msg_asc
global  _path, _iobuf, _tpath
_msg_hello  db  'DOSIME 3.0 (DIME)  Bopomofo, .cin tables, kana-kanji, Hangul',13,10,'$'
_msg_inst   db  'DOSIME: already installed.',13,10,'$'
_msg_disp   db  'DOSIME: load a CJK display layer (DTRE) first (or use /W in a Chinese Windows DOS window).',13,10,'$'
_msg_text   db  'DOSIME: Windows mode needs an 80x25 colour text screen.',13,10,'$'
_msg_win    db  'DOSIME: Windows mode (26-line text screen, IME line on row 26).',13,10,'$'
_msg_ok     db  'DOSIME loaded. Ctrl+Space: Chinese/English.',13,10,'$'
_msg_ok2    db  'DOSIME loaded. Shift+Space: Chinese/English.',13,10,'$'
_msg_xms    db  'DOSIME: XMS driver not found.',13,10,'$'
_msg_open   db  'DOSIME: cannot open a table: $'
_msg_bad    db  'DOSIME: not a DIME table (old .DIC/.ASC/.TAB files do not work): $'
_msg_xalloc db  'DOSIME: not enough XMS memory.',13,10,'$'
_msg_usr    db  'DOSIME: learned phrases loaded from DIME.USR.',13,10,'$'
_msg_cp     db  'DOSIME: cannot load the encoder table for this display: $'
_msg_saved  db  'DOSIME: learned phrases saved to DIME.USR.',13,10,'$'
_msg_nosv   db  'DOSIME: cannot write DIME.USR.',13,10,'$'
_msg_notin  db  'DOSIME: not installed.',13,10,'$'
_msg_cant   db  'DOSIME: cannot unload (INT 16h/10h hooked by a later program).',13,10,'$'
_msg_unl    db  'DOSIME: unloaded.',13,10,'$'
_msg_tab    db  'DOSIME: input table loaded (Ctrl+Shift+Space switches input methods).',13,10,'$'
_msg_asc    db  'DOSIME: associated phrases enabled.',13,10,'$'
_msg_conv   db  'DOSIME: conversion table attached.',13,10,'$'
_msg_tabfull db 'DOSIME: too many tables, extra ones ignored.',13,10,'$'
_msg_noeng  db  'DOSIME: no input method to load.',13,10,'$'
_path   times 128 db 0
_iobuf  times 4096 db 0
_tpath  times 6*128 db 0                        ; 字表路徑 / table paths
