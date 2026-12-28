/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * pmcore.h - PalmOS 前端的純 C 部分 / portable part of the PalmOS frontend
 *
 *   - pm_read：字表存在 Palm OS 資料庫裡，切成固定大小的記錄（tools/dtb2pdb.py，
 *              2 的次方，預設 32 KB）；dime 的一次讀取可能跨過記錄，這裡拆開讀；
 *   - pm_key： keyDownEvent 的 chr / keyCode / modifiers -> EPOC 前端的按鍵碼
 *              （之後走 epglue.c -> efikey.c -> doskey.c，和其他前端同一份對應）；
 *   - pm_pad： 記事本的文字（窄字元雙位元組或 UTF-16 單位），倒退鍵不會切開雙位元組字；
 *   - pm_layout：底部列依螢幕寬度換列。
 * 不用 32 位元乘除法（68000），也沒有可寫的全域變數。
 *   - pm_read: tables live in Palm OS databases cut into records of a fixed size (tools/dtb2pdb.py, a power of
 *     two, 32 KB by default); a read by dime may span records and is split here;
 *   - pm_key: chr, keyCode and modifiers of a keyDownEvent to the key codes of the EPOC frontend, and from
 *     there through epglue.c, efikey.c and doskey.c like every other frontend;
 *   - pm_pad: the text of the pad, double-byte or UTF-16 units; Backspace never splits a character;
 *   - pm_layout: wraps the bottom bar to the screen width.
 * No 32-bit multiply or divide, for the 68000, and no writable globals.
 * ========================================================================== */
#ifndef PMCORE_H
#define PMCORE_H
#include "dime.h"
#include "epglue.h"

/* 讀資料庫 db 第 rec 筆記錄的 off 起 len 位元組，成功回傳 0
   (Palm：DmQueryRecord + MemHandleLock + MemMove) */
typedef int (*pm_get_fn)(void *user, dime_u16 db, dime_u16 rec, dime_u16 off, dime_u16 len, void *dst);

typedef struct pm_db {
    dime_u16 nrec;
    dime_u8  shift;             /* 記錄大小 = 1 << shift（最後一筆除外）/ record size, the last one excepted */
    dime_u32 size;              /* 總位元組 / total bytes */
} pm_db;

/* nrec 筆記錄，第一筆 rec0 位元組、最後一筆 last 位元組；格式不對回傳負值
   nrec records, the first rec0 bytes and the last `last` bytes long; negative if the layout is wrong */
int pm_db_setup(pm_db *d, dime_u16 nrec, dime_u16 rec0, dime_u16 last);
int pm_read(const pm_db *d, pm_get_fn get, void *user, dime_u16 db, dime_u32 off, dime_u16 len, void *dst);

/* Palm 修飾鍵 / modifiers (SysEvent.h) */
#define PM_SHIFT   0x0001
#define PM_COMMAND 0x0008       /* 虛擬字元（硬體鍵、五向鍵）/ virtual characters */
#define PM_OPTION  0x0010
#define PM_CONTROL 0x0020

/* keyDownEvent -> EP_K_* 或字元，*mods = EP_*；0 = 不是輸入法的鍵（交給系統）*/
unsigned pm_key(dime_u16 chr, dime_u16 keycode, dime_u16 modifiers, unsigned *mods);

typedef struct pm_pad {
    dime_u16 *u;                /* 文字單位 / text units */
    dime_u16 n, max;
    dime_u8 narrow;             /* 1 = 雙位元組編碼 / DBCS units */
} pm_pad;

void pm_pad_insert(pm_pad *p, const dime_u16 *u, int n);
void pm_pad_backspace(pm_pad *p);        /* 刪掉最後一個字 / delete the last character */
/* 文字單位 -> 位元組（剪貼簿用；窄字元版每單位 1 位元組，Unicode 版 UTF-8），回傳長度
   Text units to bytes for the clipboard, one byte each or UTF-8 in the Unicode build; returns the length */
dime_u16 pm_pad_bytes(const pm_pad *p, char *dst, dime_u16 max);

/* 底部列換列：一列 per 格，寬字不切開，回傳列數（最多 maxrows）
   Wrap the bar at per cells without splitting wide characters; returns rows, at most maxrows */
int pm_layout(const dime_char32 *cells, int n, int per, int *rowstart, int maxrows);

#endif
