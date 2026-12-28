/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * pmcore.c - PalmOS 前端的純 C 部分 / portable part of the PalmOS frontend
 * ========================================================================== */
#include "pmcore.h"

/* 公開函式的說明在 pmcore.h / public functions are described in pmcore.h */
int pm_db_setup(pm_db *d, dime_u16 nrec, dime_u16 rec0, dime_u16 last)
{
    dime_u8 s = 8;
    if (!nrec) return DIME_E_FORMAT;
    if (nrec == 1) { d->nrec = 1; d->shift = 16; d->size = rec0; return 0; }
    while (s < 16 && ((dime_u32)1 << s) != rec0) s++;
    if (s >= 16 || last > rec0 || !last) return DIME_E_FORMAT;
    d->nrec = nrec;
    d->shift = s;
    d->size = ((dime_u32)(nrec - 1) << s) + last;
    return 0;
}

int pm_read(const pm_db *d, pm_get_fn get, void *user, dime_u16 db, dime_u32 off, dime_u16 len, void *dst)
{
    dime_u8 *o = (dime_u8 *)dst;
    if (off > d->size || len > d->size - off) return -1;
    while (len) {
        dime_u16 rec = (dime_u16)(d->shift >= 16 ? 0 : off >> d->shift);
        dime_u16 in = (dime_u16)(d->shift >= 16 ? off : off & (((dime_u32)1 << d->shift) - 1));
        dime_u32 room = d->shift >= 16 ? len : ((dime_u32)1 << d->shift) - in;
        dime_u16 n = room < len ? (dime_u16)room : len;
        if (get(user, db, rec, in, n, o) < 0) return -1;
        o += n; off += n; len = (dime_u16)(len - n);
    }
    return 0;
}

unsigned pm_key(dime_u16 chr, dime_u16 keycode, dime_u16 modifiers, unsigned *mods)
{
    (void)keycode;
    *mods = 0;
    if (modifiers & PM_SHIFT) *mods |= EP_SHIFT;
    if (modifiers & PM_CONTROL) *mods |= EP_CTRL;
    if (modifiers & PM_OPTION) *mods |= EP_FUNC;
    if (modifiers & PM_COMMAND) {               /* 虛擬字元 / virtual characters */
        switch (chr) {
        case 0x000B: return EP_K_PGUP;          /* vchrPageUp：上捲鍵 */
        case 0x000C: return EP_K_PGDN;          /* vchrPageDown */
        case 0x0132: return EP_K_UP;            /* vchrRocker* */
        case 0x0133: return EP_K_DOWN;
        case 0x0134: return EP_K_LEFT;
        case 0x0135: return EP_K_RIGHT;
        case 0x0136: return EP_K_ENTER;
        }
        return 0;                               /* 選單、啟動器等交給系統 / system keys */
    }
    switch (chr) {
    case 0x08: return EP_K_BKSP;   case 0x09: return EP_K_TAB;
    case 0x0A: case 0x0D: return EP_K_ENTER;
    case 0x1B: return EP_K_ESC;    case 0x7F: return EP_K_DEL;
    case 0x1C: return EP_K_LEFT;   case 0x1D: return EP_K_RIGHT;
    case 0x1E: return EP_K_UP;     case 0x1F: return EP_K_DOWN;
    case 0x0B: return EP_K_PGUP;   case 0x0C: return EP_K_PGDN;
    }
    if (chr >= 0x20 && chr < 0x7F) return chr;
    if ((modifiers & PM_CONTROL) && chr >= 1 && chr <= 26) return chr;
    return 0;
}

void pm_pad_insert(pm_pad *p, const dime_u16 *u, int n)
{
    int k;
    for (k = 0; k < n && p->n < p->max; k++) p->u[p->n++] = u[k];
}

void pm_pad_backspace(pm_pad *p)
{
    dime_u16 i = 0, last = 0;
    if (!p->n) return;
    if (!p->narrow) {
        p->n--;
        if (p->n && (p->u[p->n] & 0xFC00) == 0xDC00 && (p->u[p->n - 1] & 0xFC00) == 0xD800) p->n--;
        return;
    }
    while (i < p->n) { last = i; i = (dime_u16)(i + (p->u[i] >= 0x80 && i + 1 < p->n ? 2 : 1)); }
    p->n = last;
}

dime_u16 pm_pad_bytes(const pm_pad *p, char *dst, dime_u16 max)
{
    dime_u16 i, n = 0;
    for (i = 0; i < p->n; i++) {
        dime_u32 c = p->u[i];
        if (p->narrow) { if (n < max) dst[n++] = (char)c; continue; }
        if ((c & 0xFC00) == 0xD800 && i + 1 < p->n) { c = 0x10000UL + ((c & 0x3FF) << 10) + (p->u[++i] & 0x3FF); }
        if (c < 0x80) { if (n + 1 > max) break; dst[n++] = (char)c; }
        else if (c < 0x800) { if (n + 2 > max) break; dst[n++] = (char)(0xC0 | c >> 6); dst[n++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000UL) { if (n + 3 > max) break; dst[n++] = (char)(0xE0 | c >> 12);
                                  dst[n++] = (char)(0x80 | ((c >> 6) & 63)); dst[n++] = (char)(0x80 | (c & 63)); }
        else { if (n + 4 > max) break; dst[n++] = (char)(0xF0 | c >> 18); dst[n++] = (char)(0x80 | ((c >> 12) & 63));
               dst[n++] = (char)(0x80 | ((c >> 6) & 63)); dst[n++] = (char)(0x80 | (c & 63)); }
    }
    return n;
}

int pm_layout(const dime_char32 *cells, int n, int per, int *rowstart, int maxrows)
{
    return ep_layout(cells, n, per * 8, 8, 16, (const dime_u8 *)0, rowstart, maxrows);   /* 格子 = 8 點 / cells of 8 px */
}
