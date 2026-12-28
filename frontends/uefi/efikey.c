/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * efikey.c - EFI 按鍵 -> BIOS 形式（ax = 掃描碼:字元，sh = 0040:0017 shift 位元）
 *            EFI key -> BIOS-style key, so that frontends/dos/doskey.c (already
 *            verified against DOSIME) does the key mapping for UEFI too.
 *
 * 純 C，UEFIME 驅動程式與 host 重播測試共用。Pure C, shared with the host replay.
 *   - 沒有 SimpleTextInputEx 的 shift 狀態時（序列終端機等），大寫字母與 Shift 才打得出的
 *     符號視為按著 Shift，所以【聯想】的 Shift+數字照樣能選。
 *   - F12 = 中英切換（等同 Ctrl+Space），F11 = 換輸入法（等同 Ctrl+Shift+Space）：
 *     有些主控台送不出 Ctrl+Space。
 * ========================================================================== */
#include "efikey.h"

/* US 鍵盤：字元 -> 掃描碼（含 Shift 列）/ US layout scan codes */
static const char row_lo[] = "1234567890-=qwertyuiop[]asdfghjkl;'`\\zxcvbnm,./";
static const char row_hi[] = "!@#$%^&*()_+QWERTYUIOP{}ASDFGHJKL:\"~|ZXCVBNM<>?";
static const unsigned char row_sc[] = {
    0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B,0x0C,0x0D,
    0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1A,0x1B,
    0x1E,0x1F,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x28,0x29,0x2B,
    0x2C,0x2D,0x2E,0x2F,0x30,0x31,0x32,0x33,0x34,0x35 };

/* 美式鍵盤上打得出字元 c 的掃描碼，*shifted = 要不要 Shift；沒有是 0 / US scan code that types c and whether it needs Shift; 0 = none */
static int scan_of(unsigned c, int *shifted)
{
    int k;
    for (k = 0; row_lo[k]; k++) if ((unsigned char)row_lo[k] == c) { *shifted = 0; return row_sc[k]; }
    for (k = 0; row_hi[k]; k++) if ((unsigned char)row_hi[k] == c) { *shifted = 1; return row_sc[k]; }
    *shifted = 0;
    return c == ' ' ? 0x39 : 0;
}

/* 說明在 efikey.h / described in efikey.h */
dime_u16 efi_to_bios(dime_u16 scan, dime_u16 uc, dime_u32 shift, dime_u8 *sh)
{
    dime_u8 s = 0;
    int shifted, sc;
    if (shift & 0x80000000UL) {                 /* EFI_SHIFT_STATE_VALID */
        s = (dime_u8)(shift & 0x03);            /* 右 Shift 1、左 Shift 2：位元相同 / same bits as the BIOS */
        if (shift & 0x0C) s |= 0x04;            /* Ctrl */
        if (shift & 0x30) s |= 0x08;            /* Alt */
    }
    *sh = s;
    switch (scan) {                             /* 延伸鍵 / extended keys */
    case 0x01: return 0x4800;   case 0x02: return 0x5000;   /* ↑ ↓ */
    case 0x03: return 0x4D00;   case 0x04: return 0x4B00;   /* → ← */
    case 0x05: return 0x4700;   case 0x06: return 0x4F00;   /* Home End */
    case 0x07: return 0x5200;   case 0x08: return 0x5300;   /* Ins Del */
    case 0x09: return 0x4900;   case 0x0A: return 0x5100;   /* PgUp PgDn */
    case 0x17: return 0x011B;                               /* Esc */
    case 0x15: *sh = 0x06; return 0x3920;                   /* F11 = 換輸入法 / next method (Ctrl+Shift+Space) */
    case 0x16: *sh = 0x04; return 0x3920;                   /* F12 = 中英切換 / toggle (Ctrl+Space) */
    }
    if (scan >= 0x0B && scan <= 0x14) return (dime_u16)((0x3B + scan - 0x0B) << 8);   /* F1–F10 */
    if (scan) return 0;
    switch (uc) {
    case 0x0D: return 0x1C0D;
    case 0x08: return 0x0E08;
    case 0x09: return 0x0F09;
    case 0x1B: return 0x011B;
    }
    if (uc >= 0x80 || uc == 0) return 0;        /* 非 ASCII：交給程式 / not ours */
    sc = scan_of(uc, &shifted);
    if (!(shift & 0x80000000UL) && shifted) *sh |= 0x02;   /* 推測 Shift / infer Shift */
    if (*sh & 0x08) {                           /* Alt：BIOS 給 al = 0 */
        if (uc >= '1' && uc <= '9') return (dime_u16)((0x78 + uc - '1') << 8);       /* Alt+1..9 */
        if (uc == '0') return 0x8100;
        return (dime_u16)(sc << 8);
    }
    if (*sh & 0x04) {                           /* Ctrl+字母 -> 控制字元 / control code */
        unsigned lc = uc | 0x20;
        if (lc >= 'a' && lc <= 'z') return (dime_u16)((sc << 8) | (lc & 0x1F));
    }
    if (uc < 0x20) return (dime_u16)((sc << 8) | uc);
    return (dime_u16)((sc << 8) | uc);
}
