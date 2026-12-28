/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dime_types.h - DIME 的固定寬度型別 / fixed-width types
 *
 * 不依賴 <stdint.h>（Open Watcom 16-bit、PalmOS SDK、EDK2 不一定有，或位置不同）。
 * 規則：
 *   - short 一律 16 位元（16-bit x86、68k、ILP32、LP64、LLP64 皆然）；
 *   - long 在 LP64（Haiku x86_64、U-Boot/GRUB 64-bit 的 GCC）是 64 位元，
 *     這時改用 int；其餘平台 long 是 32 位元；
 *   - 不使用 int 表示寬度有意義的量：DOS 與 68k 的 int 可能只有 16 位元。
 * 前端若有自己的型別（例如 EDK2 的 UINT32），定義 DIME_USER_TYPES 為一個標頭檔名，
 * 在那裡 typedef dime_u8 ... dime_i32。
 *
 * <stdint.h> is not used: 16-bit Open Watcom, the Palm OS SDK and EDK2 may lack it or
 * keep it elsewhere.  The rules:
 *   - short is 16 bits on every target (16-bit x86, 68k, ILP32, LP64, LLP64);
 *   - long is 32 bits except on LP64 (Haiku x86_64, 64-bit GCC for U-Boot and GRUB),
 *     where int is used instead;
 *   - plain int never holds a quantity whose width matters: it may be 16 bits on DOS
 *     and 68k.
 * A frontend with types of its own, such as EDK2's UINT32, can define DIME_USER_TYPES as
 * the name of a header that provides dime_u8 ... dime_i32.
 * ========================================================================== */
#ifndef DIME_TYPES_H
#define DIME_TYPES_H

#ifdef DIME_USER_TYPES
#include DIME_USER_TYPES
#else
typedef unsigned char   dime_u8;
typedef signed char     dime_i8;
typedef unsigned short  dime_u16;
typedef signed short    dime_i16;
#if defined(__LP64__) || defined(_LP64) || \
    (defined(__SIZEOF_LONG__) && __SIZEOF_LONG__ == 8)
typedef unsigned int    dime_u32;
typedef signed int      dime_i32;
#else
typedef unsigned long   dime_u32;
typedef signed long     dime_i32;
#endif
#endif /* DIME_USER_TYPES */

typedef dime_u32 dime_char32;   /* Unicode 碼位（UTF-32）/ a Unicode code point */
typedef int      dime_bool;     /* 只用 0 / 1 / only 0 or 1 */

/* 編譯期檢查寬度（陣列長度為負就編譯失敗）/ compile-time width checks */
typedef char dime_check_u16[(sizeof(dime_u16) == 2) ? 1 : -1];
typedef char dime_check_u32[(sizeof(dime_u32) == 4) ? 1 : -1];

/* 唯讀資料的位置。PalmOS 在沒有全域變數的啟動模式下，連 const 陣列都要放進
   程式碼段；前端可以把它定義成編譯器的對應屬性。
   Placement of read-only data.  Palm OS launch modes without globals need even const arrays
   in the code segment; a frontend can define this as its compiler's attribute for that. */
#ifndef DIME_ROM
#define DIME_ROM const
#endif

#endif /* DIME_TYPES_H */
