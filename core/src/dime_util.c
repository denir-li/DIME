/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dime_util.c - 小工具：位元組順序、記憶體、UTF-16 解碼、讀字表
 *               helpers: byte order, memory, UTF-16 decoding, table reads
 *
 * 不使用 C 函式庫（DOS 版以 -zl 編譯）。字表的多位元組欄位一律逐位元組組合：
 * 68000 讀奇數位址的 word 會 bus error，字表的位元組順序也不一定和 CPU 相同。
 * No C library (the DOS build uses -zl).  Multi-byte table fields are always assembled byte by
 * byte: a 68000 takes a bus error on a word at an odd address, and a table's byte order need not
 * match the CPU's.
 * ========================================================================== */
#include "dime_int.h"

/* 讀 16／32 位元；big = 1 是大端序 / read 16 or 32 bits; big = 1 for big-endian */
dime_u16 dime_rd16(const dime_u8 *p, dime_u8 big)
{
    return big ? (dime_u16)((dime_u16)p[0] << 8 | p[1])
               : (dime_u16)((dime_u16)p[1] << 8 | p[0]);
}

dime_u32 dime_rd32(const dime_u8 *p, dime_u8 big)
{
    return big ? ((dime_u32)dime_rd16(p, 1) << 16) | dime_rd16(p + 2, 1)
               : ((dime_u32)dime_rd16(p + 2, 0) << 16) | dime_rd16(p, 0);
}

/* 寫 little-endian（學習表的檔案格式用）/ write little-endian, for the user dictionary file */
void dime_wr16le(dime_u8 *p, dime_u16 v)
{
    p[0] = (dime_u8)v;
    p[1] = (dime_u8)(v >> 8);
}

void dime_wr32le(dime_u8 *p, dime_u32 v)
{
    dime_wr16le(p, (dime_u16)v);
    dime_wr16le(p + 2, (dime_u16)(v >> 16));
}

/* 標準函式的替代品；長度是 16 位元，區域不可重疊 / stand-ins; 16-bit lengths, no overlap */
void dime_memcpy(void *d, const void *s, dime_u16 n)
{
    dime_u8 *dd = (dime_u8 *)d;
    const dime_u8 *ss = (const dime_u8 *)s;
    while (n--) *dd++ = *ss++;
}

void dime_memset(void *d, dime_u8 v, dime_u16 n)
{
    dime_u8 *dd = (dime_u8 *)d;
    while (n--) *dd++ = v;
}

int dime_memcmp(const void *a, const void *b, dime_u16 n)
{
    const dime_u8 *x = (const dime_u8 *)a, *y = (const dime_u8 *)b;
    for (; n; n--, x++, y++)
        if (*x != *y) return *x < *y ? -1 : 1;
    return 0;
}

/* n 個 UTF-32 字是否相同 / are n UTF-32 characters equal? */
int dime_c32eq(const dime_char32 *a, const dime_char32 *b, dime_u8 n)
{
    while (n--)
        if (*a++ != *b++) return 0;
    return 1;
}

/* 32 x 16 位元乘法：避免 16 位元編譯器呼叫執行期輔助函式（Watcom 的 __U4M）。
   32x16 multiply without compiler runtime helpers. */
dime_u32 dime_mul32x16(dime_u32 a, dime_u16 b)
{
    dime_u32 r = 0;
    while (b) {
        if (b & 1) r += a;
        a <<= 1;
        b >>= 1;
    }
    return r;
}

/* 成對的代理字組成一個字；落單的代理字原樣保留（字表損壞時才會出現），不會多讀。
   Surrogate pairs become one character.  A lone surrogate, which only a damaged table contains, is
   passed through; nothing is read beyond units. */
dime_u8 dime_utf16_decode(const dime_u8 *src, dime_u16 units, dime_u8 big,
                          dime_char32 *dst, dime_u8 max)
{
    dime_u8 n = 0;
    while (units && n < max) {
        dime_u32 c = dime_rd16(src, big);
        src += 2; units--;
        if (c >= 0xD800 && c <= 0xDBFF && units) {
            dime_u16 lo = dime_rd16(src, big);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                c = 0x10000UL + ((c - 0xD800) << 10) + (lo - 0xDC00);
                src += 2; units--;
            }
        }
        dst[n++] = c;
    }
    return n;
}

/* 透過前端的回呼讀字表 / read a table through the frontend's callback */
int dime_read(dime_ctx *ctx, const dime_tab *t, dime_u32 off, dime_u16 len, void *dst)
{
    return ctx->env->read(ctx->env->user, t->id, off, len, dst);
}
