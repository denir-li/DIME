/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * doskey.h - DOS 前端：BIOS 按鍵 -> dime 事件、第 26 列內容
 *            DOS frontend: BIOS keys -> dime events, row-26 contents
 *
 * 這兩部分是純 C（不碰中斷、記憶體、顯示），所以 DOS 常駐程式與 host 測試共用：
 * 差異測試用同一份程式碼把按鍵送進 DIME，和 DOSIME 2.3 的輸出逐字比對。
 * Both parts are pure C and touch no interrupts, memory or display, so the DOS TSR and the host tests share
 * them: the differential test feeds keys through this very code and compares with DOSIME 2.3 character by character.
 * ========================================================================== */
#ifndef DOSKEY_H
#define DOSKEY_H

#include "dime.h"

#define DOS_BARCELLS 80
#define DOS_A_BAR 0x1F          /* 第 26 列顏色（同 DOSIME）/ row-26 colours */
#define DOS_A_BPMF  0x1E
#define DOS_A_CUR 0x3F
#define DOS_A_NUM 0x1E
#define DOS_A_MARK 0x1E        /* 右端標記（亮黃藍底）/ right-end mark */

typedef struct dos_ime {
    dime_ctx *ctx;
    dime_u8  chinese;           /* 1 = 中文模式 / Chinese mode */
    dime_u8  togmask;           /* 中英切換的 shift 位元：04h Ctrl（預設）、03h Shift（/T）*/
    dime_u8  selmode;           /* 0 = 數字選字、1 = /A（asdfghjkl;）*/
    dime_u8  bpmflay;             /* 注音鍵盤排列 DIME_BPMF_*（/K）/ Bopomofo keyboard layout */
    dime_u8  sellbl[DIME_PAGE_MAX];
    dime_u8  selscan[DIME_PAGE_MAX];
    dime_u8  big5ui;            /* 0 = 英數標籤用 ASCII（只載入表格時，同 DOSIME）/ 0 = ASCII labels, used with tables only */
    dime_u8  info_eng;          /* info 屬於哪個引擎（0xFF = 還沒讀）/ cached engine info */
    dime_engine_info info;
    dime_char32 mark[4];        /* 右端標記：【祐】或 [祐]，缺字時「示右」/ mark text with brackets */
    dime_u8  marklen, markcells;            /* 字數、格數（0 = 不顯示）/ chars, cells (0 = off) */
} dos_ime;

/* 「這個字能不能顯示」：前端同時檢查輸出編碼與字型；NULL = 都可以。
   Can this character be shown (encoding and font)?  NULL = yes. */
typedef dime_bool (*dos_have_fn)(void *user, dime_char32 c);

void dos_ime_init(dos_ime *d, dime_ctx *ctx);
void dos_ime_set_asdf(dos_ime *d);            /* /A；26 鍵排列時無效 / ignored with a 26-key layout */
void dos_ime_set_layout(dos_ime *d, dime_u8 layout);   /* /K0 /K1 /K2 */

/* 輸入法列右端的標記（/M）：顯示「祐」；have 說「祐」不能顯示時改成「示右」，兩個都不行就不顯示。
   開啟後 dos_bar 少用 markcells 格，標記本身由前端畫在自己列寬的最右邊（各前端寬度不同）。
   回傳格數（0、2 或 4）。on = 0 關閉。
   Right-end mark (/M: full-width brackets, /M2: ASCII brackets): U+7950, or U+793A U+53F3
   when it cannot be shown; the brackets fall back to ASCII when the glyphs are missing.
   dos_bar then leaves markcells free; the frontend draws the mark at its own
   right edge.  Returns the cell count. */
dime_u8 dos_ime_set_mark(dos_ime *d, int on /* 0 off, 1 【】, 2 [] */, dos_have_fn have, void *user);
/* 目前的標記：回傳字數，*s 指向字（ASCII 1 格，其他 2 格）/ current mark: count, *s = chars (ASCII 1 cell, others 2) */
dime_u8 dos_ime_mark(const dos_ime *d, const dime_char32 **s);

/* 處理一個 BIOS 按鍵（ax = 掃描碼:字元，sh = 0040:0017 shift 狀態）。
   回傳 dime 的 DIME_R_* 旗標：有 DIME_R_COMMIT 就先取出字送出；沒有
   DIME_R_CONSUMED 就再把原按鍵交給程式。
   Returns DIME_R_* flags: deliver committed text first, then the key itself
   unless DIME_R_CONSUMED is set. */
dime_u16 dos_key(dos_ime *d, dime_u16 ax, dime_u8 sh);

/* 第 26 列的內容（UTF-32，每個非 ASCII 字佔 2 格），回傳字數；最多 80 格。
   Row-26 text; non-ASCII characters take two cells.  Returns the count. */
dime_u16 dos_bar(dos_ime *d, dime_char32 *dst, dime_u8 *attr);   /* attr 可為 0 */

#endif
