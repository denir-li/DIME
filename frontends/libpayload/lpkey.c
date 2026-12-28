/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * lpkey.c - libpayload 按鍵 -> BIOS 形式，再交給 frontends/dos/doskey.c
 *           libpayload key -> BIOS-style key for frontends/dos/doskey.c
 *
 *   - KEY_* 是 curses 的編號，數值寫在這裡，host 測試才不需要 libpayload 的標頭檔。
 *   - PS/2 驅動程式把 Ctrl 加上字母以外的鍵都變成 0，所以 Ctrl+Space 要看掃描碼。
 *   - PS/2 驅動程式的 US、DE 對照表把 PgUp、PgDn 寫反了（掃描碼 49h 給 KEY_NPAGE）；
 *     有掃描碼時以掃描碼為準，選字清單才會往對的方向翻頁。
 *   - The PS/2 driver returns 0 for Ctrl plus anything but a letter, and its
 *     layouts have PgUp and PgDn swapped, so the scan code wins when known.
 * ========================================================================== */
#include "lpkey.h"
#include "efikey.h"

#define EFI_VALID 0x80000000UL

/* 說明在 lpkey.h / described in lpkey.h */
dime_u16 lp_to_bios(dime_u32 key, unsigned mod, unsigned scan, dime_u8 *sh)
{
    dime_u8 s = (dime_u8)(((mod & 1) ? 0x02 : 0) | ((mod & 4) ? 0x04 : 0) | ((mod & 2) ? 0x08 : 0)), t;
    *sh = s;
    if (scan == 0x39 && (mod & 4)) return 0x3920;           /* Ctrl(+Shift)+Space：切換鍵 / the switch keys */
    if (key >= 0x100) {
        if (key == 0x113) { *sh = 0x06; return 0x3920; }    /* KEY_F(11) = 換輸入法 / next method */
        if (key == 0x114) { *sh = 0x04; return 0x3920; }    /* KEY_F(12) = 中英 / Chinese-English */
        if (key >= 0x109 && key <= 0x112) return (dime_u16)((0x3B + key - 0x109) << 8);   /* F1–F10 */
        if (scan == 0x49) return 0x4900;
        if (scan == 0x51) return 0x5100;
        switch (key) {
        case 0x102: return 0x5000;                          /* KEY_DOWN */
        case 0x103: return 0x4800;                          /* KEY_UP */
        case 0x104: return 0x4B00;                          /* KEY_LEFT */
        case 0x105: return 0x4D00;                          /* KEY_RIGHT */
        case 0x106: return 0x4700;                          /* KEY_HOME */
        case 0x107: return 0x0E08;                          /* KEY_BACKSPACE */
        case 0x14A: return 0x5300;                          /* KEY_DC */
        case 0x14B: return 0x5200;                          /* KEY_IC */
        case 0x152: return 0x5100;                          /* KEY_NPAGE */
        case 0x153: return 0x4900;                          /* KEY_PPAGE */
        case 0x157: return 0x1C0D;                          /* KEY_ENTER */
        case 0x166: return 0x4F00;                          /* KEY_END */
        }
        return 0;
    }
    if (key == 0 || key >= 0x80) return 0;
    if ((s & 0x04) && key < 0x1B) key += 0x60;              /* Ctrl+字母已經是控制字元 / undo Ctrl+letter */
    else if (key == 0x0A) key = 0x0D;
    /* 修飾鍵已知，不必推測；CapsLock 的大寫因此不會被當成 Shift
       modifiers are known, so CapsLock capitals are not mistaken for Shift */
    return efi_to_bios(0, (dime_u16)key, EFI_VALID | ((s & 0x02) ? 0x02 : 0) | ((s & 0x04) ? 0x08 : 0) |
                                         ((s & 0x08) ? 0x20 : 0), &t);
}
