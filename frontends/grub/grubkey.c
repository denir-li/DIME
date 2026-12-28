/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * grubkey.c - GRUB 按鍵 -> BIOS 形式，再交給 frontends/dos/doskey.c
 *             GRUB key -> BIOS-style key for frontends/dos/doskey.c
 *
 * GRUB 的按鍵值沿用 BIOS 掃描碼：GRUB_TERM_EXTENDED | 掃描碼。各終端機的差別：
 *   - BIOS 主控台（i386-pc）：Ctrl+Space 只送出空格，要看 getkeystatus 才知道按著 Ctrl；
 *     Alt+數字是「延伸鍵 | 78h..80h」；F11、F12 是 85h、86h（舊 BIOS 的 INT 16h AH=0 可能不回報）。
 *   - UEFI、at_keyboard、usb_keyboard：Ctrl、Alt 直接放在按鍵值的高位元；UEFI 不回報空格鍵的 Shift。
 *   - 序列埠：Ctrl+Space 是 NUL，GRUB 把它變成 Ctrl | 60h。
 * GRUB reuses BIOS scan codes; the terminals differ in how they report the
 * modifiers, which is what this file evens out.
 * ========================================================================== */
#include "grubkey.h"
#include "efikey.h"

#define K_SHIFT 0x01000000UL    /* 同 GRUB_TERM_SHIFT 等 / same values as grub/term.h */
#define K_CTRL  0x02000000UL
#define K_ALT   0x04000000UL
#define K_EXT   0x00800000UL
#define K_MASK  0x00FFFFFFUL

#define EFI_VALID 0x80000000UL

/* 公開函式的說明在 grubkey.h / public functions are described in grubkey.h */
dime_u16 grub_to_bios(dime_u32 key, dime_u32 status, dime_u8 *sh)
{
    dime_u32 c = key & K_MASK;
    dime_u8 s = (dime_u8)(status & 0x0F), t;    /* 右 Shift、左 Shift、Ctrl、Alt */
    dime_u16 ax;
    if (status & 0x100) s |= 0x04;              /* 左 Ctrl / left Ctrl */
    if (status & 0x200) s |= 0x08;              /* 左 Alt / left Alt */
    if (key & K_SHIFT) s |= 0x02;
    if (key & K_CTRL)  s |= 0x04;
    if (key & K_ALT)   s |= 0x08;
    *sh = s;

    if (c & K_EXT) {
        c &= 0xFF;
        if (c == 0x57 || c == 0x85) { *sh = 0x06; return 0x3920; }  /* F11 = 換輸入法 / next method (Ctrl+Shift+Space) */
        if (c == 0x58 || c == 0x86) { *sh = 0x04; return 0x3920; }  /* F12 = 中英切換 / toggle (Ctrl+Space) */
        return (dime_u16)(c << 8);
    }
    if (c == 0x60 && (key & K_CTRL)) { *sh = 0x04; return 0x3920; } /* 序列埠的 NUL / serial NUL */
    if (c == '\n') c = '\r';
    if (c == 0 || c >= 0x80) return 0;
    if (s & 0x0C)                               /* Ctrl、Alt：和 UEFI 同一套規則 / as on UEFI */
        return efi_to_bios(0, (dime_u16)c, EFI_VALID | (s & 0x03) | ((s & 0x04) ? 0x08 : 0) |
                                           ((s & 0x08) ? 0x20 : 0), &t);
    ax = efi_to_bios(0, (dime_u16)c, 0, &t);    /* 大寫與 Shift 符號：推測按著 Shift / infer Shift */
    *sh = (dime_u8)(s | t);
    return ax;
}

int grub_utf8_feed(dime_u8 b, dime_u8 *st, dime_u32 *acc, dime_u32 *out)
{
    if (*st) {
        if ((b & 0xC0) != 0x80) { *st = 0; return -1; }
        *acc = (*acc << 6) | (b & 0x3Fu);
        if (--*st) return 0;
        *out = *acc;
        return 1;
    }
    if (b >= 0xC2 && b <= 0xDF) { *acc = b & 0x1Fu; *st = 1; return 0; }
    if (b >= 0xE0 && b <= 0xEF) { *acc = b & 0x0Fu; *st = 2; return 0; }
    if (b >= 0xF0 && b <= 0xF4) { *acc = b & 0x07u; *st = 3; return 0; }
    return -1;
}
