/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * termkey.c - 序列終端機（VT100／xterm）按鍵解析 / terminal key parser
 *
 * U-Boot 這類只有位元組串流的主控台用。純 C，U-Boot 前端與 host 測試共用。
 *   Ctrl+Space（NUL）= 中英切換；Esc 後接字元 = Alt+字元；CSI／SS3 序列 = 方向鍵、
 *   功能鍵（xterm 的 1;5A 這類修飾參數也認得）；DEL（7Fh）= Backspace；LF = Enter。
 *   UTF-8 的多位元組（使用者直接貼上的中文）不是輸入法的鍵，原樣放行。
 * For consoles that offer only a byte stream, such as U-Boot's.  Pure C, shared by the U-Boot frontend and the
 * host tests.  Ctrl+Space (NUL) toggles Chinese; Esc before a character means Alt; CSI and SS3 sequences are
 * arrows and function keys, xterm's modifier parameters such as 1;5A included; DEL (7Fh) is Backspace, LF is
 * Enter.  Bytes of multi-byte UTF-8, from text pasted by the user, are not input method keys and pass through.
 * ========================================================================== */
#include "termkey.h"

#define VALID 0x80000000UL
#define SHIFT 0x00000002UL
#define CTRL  0x00000008UL
#define ALT   0x00000020UL

void termkey_init(termkey *t) { t->n = 0; t->complete = 0; }
int  termkey_pending(const termkey *t) { return t->n != 0 && !t->complete; }

static termkey *cur;                        /* 只在 feed／flush 期間有效 / valid during a call */
static int done(termkey_key *o, dime_u16 scan, dime_u16 uc, dime_u32 shift)
{
    o->scan = scan; o->uc = uc; o->shift = shift;
    cur->complete = 1;
    return TK_KEY;
}

/* CSI／SS3 的最後一個字元 -> EFI 掃描碼 / final byte -> EFI scan code */
static dime_u16 final_scan(dime_u8 f)
{
    switch (f) {
    case 'A': return 0x01; case 'B': return 0x02; case 'C': return 0x03; case 'D': return 0x04;
    case 'H': return 0x05; case 'F': return 0x06;
    case 'P': return 0x0B; case 'Q': return 0x0C; case 'R': return 0x0D; case 'S': return 0x0E;
    }
    return 0;
}

/* CSI n ~ -> EFI 掃描碼 / numbered keys */
static dime_u16 tilde_scan(unsigned n)
{
    switch (n) {
    case 1: case 7: return 0x05;  case 4: case 8: return 0x06;
    case 2: return 0x07;          case 3: return 0x08;
    case 5: return 0x09;          case 6: return 0x0A;
    case 11: return 0x0B; case 12: return 0x0C; case 13: return 0x0D; case 14: return 0x0E;
    case 15: return 0x0F; case 17: return 0x10; case 18: return 0x11; case 19: return 0x12;
    case 20: return 0x13; case 21: return 0x14; case 23: return 0x15; case 24: return 0x16;
    }
    return 0;
}

/* 解讀 ESC [ 或 ESC O 開頭的序列，包括修飾鍵參數 / decode a sequence starting with ESC [ or ESC O, modifier parameter included */
static int parse_seq(termkey *t, termkey_key *o)
{
    unsigned p[2] = { 0, 0 }, np = 0, k;
    dime_u8 f = t->buf[t->n - 1];
    dime_u32 sh = 0;
    for (k = 2; k + 1 < t->n; k++) {
        dime_u8 c = t->buf[k];
        if (c >= '0' && c <= '9') { if (np == 0) np = 1; p[np - 1] = p[np - 1] * 10 + (c - '0'); }
        else if (c == ';' && np < 2) np++;
    }
    if (np == 2 && p[1] > 1) {              /* xterm 修飾參數：1 + Shift 1、Alt 2、Ctrl 4 */
        unsigned m = p[1] - 1;
        sh = VALID | ((m & 1) ? SHIFT : 0) | ((m & 2) ? ALT : 0) | ((m & 4) ? CTRL : 0);
    }
    if (f == '~') return done(o, tilde_scan(p[0]), 0, sh);
    return done(o, final_scan(f), 0, sh);
}

/* 公開函式的說明在 termkey.h / public functions are described in termkey.h */
int termkey_feed(termkey *t, dime_u8 b, termkey_key *o)
{
    cur = t;
    if (t->complete) { t->n = 0; t->complete = 0; }
    if (t->n == 0) {
        t->buf[0] = b; t->n = 1;
        if (b == 0x1B) return TK_MORE;
        switch (b) {
        case 0x00: return done(o, 0, ' ', VALID | CTRL);       /* Ctrl+Space */
        case 0x7F: return done(o, 0, 0x08, 0);                 /* DEL -> Backspace */
        case 0x0A: return done(o, 0, 0x0D, 0);                 /* LF -> Enter */
        }
        if (b >= 0x80) return done(o, 0, 0, 0);                /* UTF-8：放行 / pass through */
        return done(o, 0, b, 0);
    }
    if (t->n < sizeof t->buf) t->buf[t->n++] = b;
    if (t->n == 2) {
        if (b == '[' || b == 'O') return TK_MORE;
        if (b >= 0x20 && b < 0x7F) return done(o, 0, b, VALID | ALT);   /* Alt+字元 */
        return done(o, 0x17, 0, 0);                            /* Esc + 控制字元：當成 Esc */
    }
    if ((b >= 0x40 && b <= 0x7E && !(t->buf[1] == '[' && t->n == 3 && b == '[')) || t->n == sizeof t->buf)
        return parse_seq(t, o);
    return TK_MORE;
}

int termkey_flush(termkey *t, termkey_key *o)
{
    cur = t;
    if (!t->n || t->complete) return TK_MORE;
    if (t->n == 1 && t->buf[0] == 0x1B) return done(o, 0x17, 0, 0);   /* 單獨的 Esc / a lone Esc */
    return parse_seq(t, o);
}
