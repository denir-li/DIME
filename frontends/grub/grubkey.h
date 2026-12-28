/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
#ifndef GRUBKEY_H
#define GRUBKEY_H
#include "dime_types.h"

/* GRUB 的按鍵 -> BIOS 形式（ax = 掃描碼:字元，*sh = 0040:0017 的低 4 位元），0 = 不是輸入法的鍵。
   純 C，GRUB 模組與 host 重播測試共用。
     key     grub_getkey() 的值（GRUB_TERM_*）
     status  grub_getkeystatus() 的值；沒有可靠的即時狀態就給 0
   GRUB key -> BIOS-style key; 0 = not a key for the input method.  Pure C,
   shared by the module and the host replay.  Pass status 0 when the terminal
   has no trustworthy live modifier state. */
dime_u16 grub_to_bios(dime_u32 key, dime_u32 status, dime_u8 *sh);

/* 序列埠送來的 UTF-8：一次一個位元組。回傳 1 = *out 是一個完整的字，0 = 還要更多，
   -1 = 這個位元組不屬於 UTF-8 序列（照原樣處理）。*st、*acc 由呼叫端保存，初值 0。
   UTF-8 arriving on a serial port, one byte at a time.  Returns 1 when *out holds a character, 0 when more is
   needed, -1 for a byte outside any UTF-8 sequence, to be handled as it is.  The caller keeps *st and *acc,
   both initially 0. */
int grub_utf8_feed(dime_u8 b, dime_u8 *st, dime_u32 *acc, dime_u32 *out);

#endif
