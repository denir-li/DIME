/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
#ifndef TERMKEY_H
#define TERMKEY_H
#include "dime_types.h"

/* 序列終端機的位元組 -> EFI 形式的按鍵（再交給 efikey.c 轉成 BIOS 形式）。
   Serial terminal bytes -> EFI-style keys (then efikey.c -> BIOS style). */
typedef struct termkey_key { dime_u16 scan, uc; dime_u32 shift; } termkey_key;
typedef struct termkey {
    dime_u8 buf[12];            /* 這個按鍵的原始位元組（放行時原樣送出）/ raw bytes */
    dime_u8 n;
    dime_u8 complete;           /* buf 是上一個完整的鍵，下一次送入時清掉 / last key */
} termkey;

#define TK_MORE 0               /* 還要更多位元組 / need more bytes */
#define TK_KEY  1               /* *out 是一個完整的鍵 / a complete key */

void termkey_init(termkey *t);
/* 送入一個位元組；回傳 TK_KEY 時 *out 有效，t->buf[0..n) 是它的原始位元組，下一次送入前有效。
   Feed one byte.  On TK_KEY *out is valid and t->buf[0..n) holds its raw bytes until the next feed. */
int  termkey_feed(termkey *t, dime_u8 b, termkey_key *out);
/* 逾時（單獨的 Esc、不完整的序列）：有東西就當成一個鍵 / timeout: flush what is pending */
int  termkey_flush(termkey *t, termkey_key *out);
int  termkey_pending(const termkey *t);

#endif
