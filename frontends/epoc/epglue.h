/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * epglue.h - EPOC 前端的純 C 部分：按鍵轉換、輸出編碼、組字事件、點陣字查詢
 *            portable part of the EPOC frontend (FEP): key translation,
 *            output encoding, composition events and glyph lookup
 *
 * EPOC Release 5（Psion Series 5mx、Revo、Oregon Scientific OsariS）是窄字元版本：
 * TText 是 8 位元，中文要用 Big5 等雙位元組編碼送進編輯器（和當年的外掛中文一樣）。
 * ER5U、ER6 以後的 Unicode 版本，TText 是 16 位元，直接送 UTF-16。
 * 兩種都用 dime_u16 的「文字單位」表示：窄字元版每個單位 < 100h。
 * ER5 is a narrow build (8-bit TText): CJK text goes to editors as DBCS bytes
 * through a codepage encoder table (dimec.py codepage).  Unicode builds use
 * UTF-16.  Both are represented as dime_u16 text units.
 *
 * 另一種窄字元輸出是 UTF-8（ep_set_utf8）：給裝了 enfour UniFEP 的機器用，
 * 它的文件文字是 UTF-8（只有 BMP，最多 3 個位元組）。
 * The other narrow output is UTF-8 (ep_set_utf8), for machines running enfour's UniFEP, where
 * document text is UTF-8 (BMP only, up to 3 bytes).
 *
 * DimeFep.cpp 把事件轉成 FEP 的動作；host 測試（tests/eptest.c）直接檢查事件。
 * DimeFep.cpp turns the events into FEP actions; the host test tests/eptest.c checks them directly.
 * ========================================================================== */
#ifndef EPGLUE_H
#define EPGLUE_H
#include "dime.h"
#include "doskey.h"

#define EP_STARTED 0            /* 開始組字 / composition starts */
#define EP_STOPPED 1            /* 結束組字（之前沒有 confirmed 就是取消）/ ends */
#define EP_CHANGED 2            /* 組字內容（confirmed = 送出）/ text (confirmed = commit) */
#define EP_MAXSEG (DIME_MAX_SEG)
#define EP_PRE_MAX 64
#define EP_BUF (3 * (EP_PRE_MAX + DIME_COMMIT_MAX) + 8)   /* UTF-8 最多 3 個單位 / up to 3 units */

typedef struct ep_event {
    int op;                     /* EP_* */
    const dime_u16 *text;       /* 文字單位 / text units */
    int len;                    /* 單位數 / units */
    int confirmed;
    int caret;                  /* 游標（單位）/ insertion point */
    int nseg;
    int sstart[EP_MAXSEG], send[EP_MAXSEG];  /* 分段（單位）/ segments */
    int sactive[EP_MAXSEG];     /* 1 = 正在轉換的段 / segment being converted */
} ep_event;

typedef void (*ep_emit_fn)(void *user, const ep_event *ev);
typedef int (*ep_read_fn)(void *user, dime_u16 table, dime_u32 off, dime_u16 len, void *dst);

/* EPOC 修飾鍵（DimeFep.cpp 從 EModifier* 轉過來）/ modifiers, mapped from EModifier* */
#define EP_SHIFT 0x01
#define EP_CTRL  0x02
#define EP_FUNC  0x04           /* Psion 鍵 / Fn：當成 Alt / treated as Alt */

/* 非字元鍵（DimeFep.cpp 從 EKey* 轉過來，不依賴 SDK 的數值）
   non-character keys, mapped from the SDK's EKey* names (values not assumed) */
enum {
    EP_K_LEFT = 0x1001, EP_K_RIGHT, EP_K_UP, EP_K_DOWN, EP_K_HOME, EP_K_END,
    EP_K_PGUP, EP_K_PGDN, EP_K_INS, EP_K_DEL, EP_K_ESC, EP_K_BKSP, EP_K_ENTER, EP_K_TAB,
    EP_K_F1 = 0x1021           /* EP_K_F1 + 0..11 */
};

typedef struct ep_ime {
    dos_ime dos;                /* 按鍵對應沿用 doskey.c / key mapping from doskey.c */
    dime_ctx *ctx;
    int inl;                    /* 1 = inline 組字；0 = 組字顯示在底部的列（同 DOS 第 26 列）/ inline, or shown in the bar */
    int active;
    ep_emit_fn emit;
    void *user;
    /* 編碼表（窄字元版）；cp_n = 0 表示 Unicode 版 / encoder (narrow builds) */
    ep_read_fn rd;
    void *rduser;
    dime_u16 cp_tab;
    dime_u8 cp_big;
    dime_u32 cp_n;
    dime_u8 utf8;               /* 1 = 輸出 UTF-8（UniFEP）/ output UTF-8 (UniFEP) */
    dime_u16 buf[EP_BUF];
} ep_ime;

/* 初始化；事件以 emit(user, ev) 送出，在 ep_key 等函式裡同步呼叫
   Set up.  Events arrive through emit(user, ev), called synchronously from ep_key and the like */
void ep_init(ep_ime *e, dime_ctx *ctx, int inl, ep_emit_fn emit, void *user);
/* 窄字元版：指定編碼表（dime 表格編號，透過 rd 讀取）；失敗回傳負值。
   narrow builds: use encoder table t (read through rd). */
int  ep_set_encoder(ep_ime *e, ep_read_fn rd, void *rduser, dime_u16 t);
/* 窄字元版：輸出 UTF-8（BMP；給 UniFEP），不用編碼表 / narrow builds: UTF-8 output (BMP, for UniFEP) */
void ep_set_utf8(ep_ime *e);
/* 可當成 dime_env.can_output（user = ep_ime*）/ usable as dime_env.can_output */
dime_bool ep_can_output(void *ep, dime_char32 c);
/* 一個字元 -> 文字單位，回傳單位數；送不出去的字是 '?'
   One character to output units; returns their number.  Undeliverable characters become '?'. */
int  ep_units(ep_ime *e, dime_char32 c, dime_u16 *o);
/* UTF-8 文字 t[0..n) 最後（prev）或最前（next）一個字佔幾個位元組；不是完整的多位元組字就是 1，
   n <= 0 時是 0 / bytes in the last (prev) or first (next) character of UTF-8 text t[0..n):
   1 unless it is a complete multi-byte character, 0 when n <= 0 */
int  ep_utf8_prev(const dime_u8 *t, int n);
int  ep_utf8_next(const dime_u8 *t, int n);

/* 前端在 ep_key 之前呼叫：整理符號鍵的修飾鍵，回傳要用的字元。scan 是 TKeyEvent::iScanCode
   frontends call this before ep_key: settles the modifiers of symbol keys, returns the code */
unsigned ep_symbol(ep_ime *e, unsigned code, unsigned *mods, unsigned scan);
/* 一個按鍵：code = 字元（< 80h）或 EP_K_*；mods = EP_*。
   回傳 1 = 輸入法用掉了；0 = 原按鍵要在送出的字之後繼續交給程式。
   One key: code = a character below 80h or EP_K_*, mods = EP_*.  Returns 1 if the input method used it, 0 if
   it must go on to the application after any committed text. */
int  ep_key(ep_ime *e, unsigned code, unsigned mods);
void ep_deactivate(ep_ime *e);  /* 失去焦點：送出組字中的內容 / commit pending */
/* 底部列（候選字、bar 模式的組字）的內容，同 DOS 第 26 列 / bar cells */
dime_u16 ep_bar(ep_ime *e, dime_char32 *cells, dime_u8 *attr);

/* 點陣字檔 / glyph files:
   DIMEGLY1（tools/mkhiifont.py --epoc）：16x16，沒有 ASCII，檔頭 16 位元組；
   DIMEGLY2（tools/mkglyph.py，例如精品點陣體 7x7、9x9）：格子大小記在檔頭，含窄字 ASCII；
   flags bit1 = 檔頭後面有 96 位元組的 ASCII 字寬表（比例字寬，例如俐方體）。
   DIMEGLY1 is 16x16 without ASCII, with a 16-byte header; DIMEGLY2 records its cell size in the header and
   includes narrow ASCII; bit 1 of its flags means that 96 bytes of ASCII widths follow the header. */
typedef struct ep_glyinfo {
    dime_u32 count;             /* 字數 / glyphs */
    dime_u32 index;             /* 碼位陣列的位移 / offset of the u16 LE code array */
    dime_u32 glyphs;            /* 點陣的位移 / offset of the bitmaps */
    dime_u16 size;              /* 每字位元組 = rowbytes x h / bytes per glyph */
    dime_u8  w, h, rowbytes;    /* 寬字的寬、高 / wide cell */
    dime_u8  nw;                /* 窄字（ASCII）寬 / narrow cell width */
    dime_u8  ascii;             /* 1 = 檔案裡有 ASCII / file has ASCII glyphs */
    dime_u8  prop;              /* 1 = ASCII 用比例字寬（pw）/ proportional ASCII (pw) */
    dime_u8  pw[96];            /* 20h..7Fh 的前進寬度 / advances of 20h..7Fh */
} ep_glyinfo;
/* 檔頭最多這麼長（DIMEGLY2 加字寬表）/ longest header (DIMEGLY2 with its width table) */
#define EP_GLYHDR 128
/* 從檔頭讀出格式；len = 讀到的位元組數（至少 32，有字寬表要 128），不認得回傳負值
   parse a header of len bytes (32 minimum, 128 with a width table) */
int  ep_glyph_info(const dime_u8 *hdr, int len, ep_glyinfo *g);
/* 一格的寬度：ASCII 用 pw（NULL = 一律 nw），其他 ww / cell width; pw may be NULL */
int  ep_cellw(dime_char32 c, int nw, int ww, const dime_u8 *pw);
/* index 是碼位陣列（u16 LE），回傳第幾個字，沒有回傳 -1 / lookup in the sorted code array */
long ep_glyph_find(const dime_u8 *index, dime_u32 count, dime_char32 c);
/* 還沒造的字（U+E000–F8FF）沒有字形時，畫出和 DTRE 相同的記號；bits 要放得下 g->size。不是造字或格子太小回傳 0
   the mark DTRE uses for a private-use character without a glyph; bits holds g->size bytes.  0 = not one, or too small */
int  ep_glyph_diy(const ep_glyinfo *g, dime_char32 c, dime_u8 *bits);
/* 底部列換列（以點計）：每格寬度見 ep_cellw，寬字不切開，回傳列數（最多 maxrows）
   wrap the bar in pixels (cell widths as ep_cellw); returns rows */
int  ep_layout(const dime_char32 *cells, int n, int width, int nw, int ww, const dime_u8 *pw,
               int *rowstart, int maxrows);

#endif
