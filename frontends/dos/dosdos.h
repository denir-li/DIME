/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dosdos.h - DOSIME 3 的 DOS 專用定義（OpenWatcom 16-bit small model）
 *            DOS-specific definitions for DOSIME 3
 * ========================================================================== */
#ifndef DOSDOS_H
#define DOSDOS_H

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;

#define QSIZE     128           /* 輸出佇列（位元組，2 的次方）/ output queue */
#define BAR       0x0FA0        /* 第 26 列在文字頁的位移 / offset of row 26 */
#define BARCELLS  80
#define DOS_CTX_BYTES 18048     /* start.asm 的 CTXSEG 大小，要 >= dime_ctx_size()（dosinit.c 檢查）/ size of CTXSEG, checked by dosinit.c */

#pragma pack(__push, 1)
typedef struct { u32 len; u16 sh; u32 so; u16 dh; u32 dofs; } XMove;
#pragma pack(__pop)

/* ---- start.asm ---- */
extern u32 old16, old10, xmsdrv;
extern u16 pspseg;
extern char resend;
u32  bios_key(u16 fn);
#pragma aux bios_key __parm [__ax] __value [__dx __ax] __modify [__ax __dx]
u16  xms_move(XMove *m);
#pragma aux xms_move __parm [__si] __value [__ax] __modify [__ax __bx __dx]
u32  xms_call(u16 ax, u16 dx);
#pragma aux xms_call __parm [__ax] [__dx] __value [__dx __ax] __modify [__ax __bx __dx]

u8   inb(u16 port);
#pragma aux inb = "in al,dx" __parm [__dx] __value [__al]
void outb(u16 port, u8 v);
#pragma aux outb = "out dx,al" __parm [__dx] [__al]
void outw(u16 port, u16 v);
#pragma aux outw = "out dx,ax" __parm [__dx] [__ax]
void _disable(void);
#pragma aux _disable = "cli"
void _enable(void);
#pragma aux _enable = "sti"

#define MKFP(s, o)  ((void __far *)(((u32)(s) << 16) | (u16)(o)))
#define BDA8(o)     (*(u8 __far *)MKFP(0x40, (o)))
#define BDA16(o)    (*(u16 __far *)MKFP(0x40, (o)))

/* ---- dosres.c ---- */
#define CP_UTF8   65001u        /* DTRE /C65001：輸出 UTF-8，不需要編碼表 / UTF-8, no encoder table */
extern u8   utf8, wholech;
extern u16  tseg, cphdl, xhdl[];
extern u32  cpn;
extern u8   ctxmem[];                  /* start.asm 的 CTXSEG */
extern u8   cpbig, winmode, crtc09, crtc12, nxhdl;
extern XMove xmove;
extern dime_env env;
extern dos_ime dos;
extern dime_ctx *ctx;
void res_init(void);
void draw_bar(void);
int  textok(void);

#endif
