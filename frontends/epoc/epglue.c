/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * epglue.c - EPOC 前端的純 C 部分 / portable part of the EPOC frontend
 *
 * 按鍵：EPOC 的 TKeyEvent（DimeFep.cpp 先轉成 EP_K_*、EP_*）-> EFI 形式 -> efikey.c
 *       -> doskey.c，和 DOS、UEFI、U-Boot、Haiku 版是同一份對應。
 * 輸出：窄字元版用編碼表（和 DOSIME 3 的 CP<n>.DTB 相同）把字轉成雙位元組。
 * 組字：inline 模式送 STARTED / CHANGED / STOPPED；bar 模式只送出字，組字和候選字
 *       都在底部的列（ep_bar = DOS 的第 26 列）。
 * 不用寫入的全域變數（EPOC 的 DLL 不能有可寫的靜態資料）。
 * Keys: a TKeyEvent, turned into EP_K_* and EP_* by DimeFep.cpp, takes its EFI form and passes efikey.c and
 * doskey.c, the same mapping as on DOS, UEFI, U-Boot and Haiku.  Output: narrow builds use an encoder table, the
 * CP<n>.DTB of DOSIME 3, for double-byte text.  Composition: inline mode emits STARTED, CHANGED and STOPPED; bar
 * mode emits committed text only, with everything else in the bottom bar (ep_bar, row 26 of DOS).
 * No writable globals, since an EPOC DLL cannot have writable static data.
 * ========================================================================== */
#include "epglue.h"
#include "dtre_diy.h"
#include "efikey.h"

/* 公開函式的說明在 epglue.h / public functions are described in epglue.h */
void ep_init(ep_ime *e, dime_ctx *ctx, int inl, ep_emit_fn emit, void *user)
{
    dos_ime_init(&e->dos, ctx);
    e->ctx = ctx;
    e->inl = inl;
    e->active = 0;
    e->emit = emit;
    e->user = user;
    e->cp_n = 0;                                /* Unicode 版；之後可設編碼表或 UTF-8 / until an encoder is set */
    e->utf8 = 0;
}

int ep_set_encoder(ep_ime *e, ep_read_fn rd, void *rduser, dime_u16 t)
{
    dime_u8 h[20];
    if (rd(rduser, t, 0, 20, h) < 0 || h[0] != 'D' || h[1] != 'I' || h[4] != 5) return DIME_E_FORMAT;
    e->rd = rd;
    e->rduser = rduser;
    e->cp_tab = t;
    e->cp_big = h[6];
    e->cp_n = e->cp_big ? ((dime_u32)h[16] << 24 | (dime_u32)h[17] << 16 | (dime_u32)h[18] << 8 | h[19])
                        : ((dime_u32)h[19] << 24 | (dime_u32)h[18] << 16 | (dime_u32)h[17] << 8 | h[16]);
    return 0;
}

void ep_set_utf8(ep_ime *e)
{
    e->utf8 = 1;
    e->cp_n = 0;
}

/* 編碼表：(u32 碼位, u16 本地碼) 依碼位排序；0 = 送不出去 / 0 = not representable */
static dime_u16 encode(ep_ime *e, dime_char32 c)
{
    dime_u32 lo = 0, hi = e->cp_n;
    dime_u8 b[6];
    if (c < 0x80) return (dime_u16)c;
    while (lo < hi) {
        dime_u32 mid = (lo + hi) >> 1, v;
        if (e->rd(e->rduser, e->cp_tab, 64 + mid * 6, 6, b) < 0) return 0;
        v = e->cp_big ? ((dime_u32)b[0] << 24 | (dime_u32)b[1] << 16 | (dime_u32)b[2] << 8 | b[3])
                      : ((dime_u32)b[3] << 24 | (dime_u32)b[2] << 16 | (dime_u32)b[1] << 8 | b[0]);
        if (v == c) return e->cp_big ? (dime_u16)(b[4] << 8 | b[5]) : (dime_u16)(b[5] << 8 | b[4]);
        if (v < c) lo = mid + 1; else hi = mid;
    }
    return 0;
}

dime_bool ep_can_output(void *ep, dime_char32 c)
{
    ep_ime *e = (ep_ime *)ep;
    if (e->utf8) return c < 0x10000UL && (c < 0xD800 || c > 0xDFFF);   /* UniFEP 只認 BMP / BMP only */
    if (!e->cp_n) return c < 0x110000UL;
    return encode(e, c) != 0;
}

int ep_units(ep_ime *e, dime_char32 c, dime_u16 *o)
{
    if (e->utf8) {                              /* UTF-8，每個位元組一個單位 / one unit per byte */
        if (c >= 0x10000UL || (c >= 0xD800 && c <= 0xDFFF)) c = '?';
        if (c < 0x80) { o[0] = (dime_u16)c; return 1; }
        if (c < 0x800) { o[0] = (dime_u16)(0xC0 | c >> 6); o[1] = (dime_u16)(0x80 | (c & 0x3F)); return 2; }
        o[0] = (dime_u16)(0xE0 | c >> 12); o[1] = (dime_u16)(0x80 | ((c >> 6) & 0x3F));
        o[2] = (dime_u16)(0x80 | (c & 0x3F));
        return 3;
    }
    if (e->cp_n) {
        dime_u16 b = encode(e, c);
        if (!b) b = '?';
        if (b > 0xFF) { o[0] = (dime_u16)(b >> 8); o[1] = (dime_u16)(b & 0xFF); return 2; }
        o[0] = b;
        return 1;
    }
    if (c >= 0x10000UL) {
        c -= 0x10000UL;
        o[0] = (dime_u16)(0xD800 | (c >> 10));
        o[1] = (dime_u16)(0xDC00 | (c & 0x3FF));
        return 2;
    }
    o[0] = (dime_u16)c;
    return 1;
}

int ep_utf8_next(const dime_u8 *t, int n)
{
    int len, i;
    if (n <= 0) return 0;
    len = t[0] < 0xC2 || t[0] > 0xF4 ? 1 : t[0] < 0xE0 ? 2 : t[0] < 0xF0 ? 3 : 4;
    if (len > n) return 1;
    for (i = 1; i < len; i++) if ((t[i] & 0xC0) != 0x80) return 1;
    return len;
}

int ep_utf8_prev(const dime_u8 *t, int n)
{
    int len;
    for (len = 2; len <= 4 && len <= n; len++)
        if (ep_utf8_next(t + n - len, len) == len) return len;
    return n > 0;
}

/* 送出沒有內容的事件（開始、結束）/ emit an event without text: start or stop */
static void ev_simple(ep_ime *e, int op)
{
    ep_event v;
    v.op = op; v.text = e->buf; v.len = 0; v.confirmed = 0; v.caret = 0; v.nseg = 0;
    e->emit(e->user, &v);
}

/* 送出的字：CHANGED(confirmed) + STOPPED / committed text */
static void flush_commit(ep_ime *e)
{
    dime_char32 c[DIME_COMMIT_MAX];
    dime_u16 n, k;
    int len = 0;
    ep_event v;
    while ((n = dime_take_commit(e->ctx, c, DIME_COMMIT_MAX)) != 0)
        for (k = 0; k < n && len + 3 <= EP_BUF; k++) len += ep_units(e, c[k], e->buf + len);
    if (!len) return;
    if (!e->active) ev_simple(e, EP_STARTED);
    v.op = EP_CHANGED; v.text = e->buf; v.len = len; v.confirmed = 1; v.caret = len;
    v.nseg = 1; v.sstart[0] = 0; v.send[0] = len; v.sactive[0] = 0;
    e->emit(e->user, &v);
    ev_simple(e, EP_STOPPED);
    e->active = 0;
}

/* inline 模式：組字中的內容 / inline composition */
static void show_preedit(ep_ime *e)
{
    dime_preedit pe;
    ep_event v;
    int off[EP_PRE_MAX + 1], len = 0, k, s;
    if (!e->inl) return;
    dime_get_preedit(e->ctx, &pe);
    if (!e->dos.chinese) pe.len = 0;
    if (!pe.len) {
        if (e->active) { ev_simple(e, EP_STOPPED); e->active = 0; }   /* 取消 / cancel */
        return;
    }
    for (k = 0; k < (int)pe.len && k < EP_PRE_MAX; k++) { off[k] = len; len += ep_units(e, pe.text[k], e->buf + len); }
    off[k] = len;
    if (!e->active) { ev_simple(e, EP_STARTED); e->active = 1; }
    v.op = EP_CHANGED; v.text = e->buf; v.len = len; v.confirmed = 0; v.nseg = 0;
    for (s = 0; s < pe.nseg && v.nseg < EP_MAXSEG; s++) {
        int a = pe.seg[s].start, b = pe.seg[s].start + pe.seg[s].len;
        if (a > k) a = k;
        if (b > k) b = k;
        v.sstart[v.nseg] = off[a]; v.send[v.nseg] = off[b];
        v.sactive[v.nseg] = (pe.seg[s].kind & 0x7F) == DIME_SEG_ACTIVE;
        v.nseg++;
    }
    if (!v.nseg) { v.sstart[0] = 0; v.send[0] = len; v.sactive[0] = 0; v.nseg = 1; }
    v.caret = off[(int)pe.caret < k ? (int)pe.caret : k];
    e->emit(e->user, &v);
}

/* EPOC 按鍵 -> EFI 形式（掃描碼、字元、shift 狀態）/ EPOC key -> EFI-style key */
static dime_u16 to_bios(unsigned code, unsigned mods, dime_u8 *sh)
{
    dime_u32 shift = 0x80000000UL;
    dime_u16 scan = 0, uc = 0;
    if (mods & EP_SHIFT) shift |= 0x02;
    if (mods & EP_CTRL) shift |= 0x08;
    if (mods & EP_FUNC) shift |= 0x20;
    switch (code) {
    case EP_K_UP:    scan = 0x01; break;  case EP_K_DOWN: scan = 0x02; break;
    case EP_K_RIGHT: scan = 0x03; break;  case EP_K_LEFT: scan = 0x04; break;
    case EP_K_HOME:  scan = 0x05; break;  case EP_K_END:  scan = 0x06; break;
    case EP_K_INS:   scan = 0x07; break;  case EP_K_DEL:  scan = 0x08; break;
    case EP_K_PGUP:  scan = 0x09; break;  case EP_K_PGDN: scan = 0x0A; break;
    case EP_K_ESC:   scan = 0x17; break;
    case EP_K_ENTER: uc = 0x0D; break;    case EP_K_BKSP: uc = 0x08; break;
    case EP_K_TAB:   uc = 0x09; break;
    default:
        if (code >= EP_K_F1 && code < EP_K_F1 + 12) scan = (dime_u16)(0x0B + code - EP_K_F1);
        else if (code >= 0x20 && code < 0x7F) uc = (dime_u16)code;
        else if ((mods & EP_CTRL) && code >= 1 && code <= 26) uc = (dime_u16)(code | 0x60);   /* Ctrl+字母 */
    }
    if (!scan && !uc) return 0;
    return efi_to_bios(scan, uc, shift, sh);
}

/* EPOC 鍵盤的符號要靠 Shift 或 Fn，位置也和 US 鍵盤不同，所以不看按了什麼修飾鍵，只看得到
   的字元，依 US 鍵盤推出 Shift。 / Symbols need Shift or Fn on EPOC keyboards, in other places
   than on a US one: go by the character produced and infer Shift as on a US keyboard. */
unsigned ep_symbol(ep_ime *e, unsigned code, unsigned *mods, unsigned scan)
{
    static const char shifted[] = "!@#$%^&*()_+{}:\"~|<>?", wanted[] = ";,./-<>?:!\"()";
    dime_preedit pe;
    int k;
    if ((*mods & EP_CTRL) || code <= 0x20 || code >= 0x7F) return code;
    if ((code | 0x20) >= 'a' && (code | 0x20) <= 'z') return code;
    if (code >= '0' && code <= '9') {           /* Revo 的數字要按 Fn / Revo digits need Fn */
        if (scan != code) *mods &= ~(unsigned)EP_FUNC;
        return code;
    }
    if ((*mods & EP_FUNC) && scan >= '2' && scan <= '8') {
        /* Fn+2..8 加詞：只在組字中，而且這個鍵不是標點或注音 / add a phrase: only while
           composing, and not where the key gives punctuation or a bopomofo symbol */
        for (k = 0; wanted[k] && (unsigned char)wanted[k] != code; k++) ;
        dime_get_preedit(e->ctx, &pe);
        if (!wanted[k] && e->dos.chinese && pe.len) return scan;
    }
    *mods &= ~(unsigned)(EP_FUNC | EP_SHIFT);
    for (k = 0; shifted[k]; k++) if ((unsigned char)shifted[k] == code) *mods |= EP_SHIFT;
    return code;
}

int ep_key(ep_ime *e, unsigned code, unsigned mods)
{
    dime_u8 sh;
    dime_u16 ax = to_bios(code, mods, &sh), r;
    r = ax ? dos_key(&e->dos, ax, sh) : 0;
    flush_commit(e);
    show_preedit(e);
    return (r & DIME_R_CONSUMED) != 0;
}

void ep_deactivate(ep_ime *e)
{
    dime_commit(e->ctx);
    flush_commit(e);
    show_preedit(e);
}

dime_u16 ep_bar(ep_ime *e, dime_char32 *cells, dime_u8 *attr)
{
    return dos_bar(&e->dos, cells, attr);
}

long ep_glyph_find(const dime_u8 *index, dime_u32 count, dime_char32 c)
{
    dime_u32 lo = 0, hi = count;
    if (c > 0xFFFF) return -1;
    while (lo < hi) {
        dime_u32 mid = (lo + hi) >> 1;
        dime_u16 v = (dime_u16)(index[2 * mid] | index[2 * mid + 1] << 8);
        if (v == c) return (long)mid;
        if (v < c) lo = mid + 1; else hi = mid;
    }
    return -1;
}

int ep_glyph_diy(const ep_glyinfo *g, dime_char32 c, dime_u8 *bits)
{
    int x, y;
    if (!DTRE_IS_PUA(c) || !DTRE_DIY_FITS(g->w, g->h)) return 0;
    for (y = 0; y < g->h; y++) {
        unsigned long v = dtre_diy_row(g->w, g->h, y);
        for (x = 0; x < g->rowbytes; x++) { *bits++ = (dime_u8)(v >> 24); v <<= 8; }
    }
    return 1;
}

int ep_glyph_info(const dime_u8 *h, int len, ep_glyinfo *g)
{
    int k;
    if (len < 32) return DIME_E_FORMAT;
    for (k = 0; k < 7; k++) if (h[k] != (dime_u8)"DIMEGLY"[k]) return DIME_E_FORMAT;
    g->count = (dime_u32)h[8] | (dime_u32)h[9] << 8 | (dime_u32)h[10] << 16 | (dime_u32)h[11] << 24;
    g->prop = 0;
    if (h[7] == '1') {
        g->w = 16; g->h = 16; g->rowbytes = 2; g->nw = 8; g->ascii = 0; g->index = 16;
    } else if (h[7] == '2') {
        g->w = h[12]; g->h = h[13]; g->rowbytes = h[14]; g->nw = h[16]; g->ascii = 1; g->index = 32;
        if (!g->w || !g->h || !g->nw || g->w > 32 || g->h > 32 || g->rowbytes > 4) return DIME_E_FORMAT;
        if (h[15] & 2) {                        /* ASCII 字寬表 / ASCII width table */
            if (len < EP_GLYHDR) return DIME_E_FORMAT;
            for (k = 0; k < 96; k++) {
                g->pw[k] = h[32 + k];
                if (!g->pw[k] || g->pw[k] > g->nw) return DIME_E_FORMAT;
            }
            g->prop = 1; g->index = EP_GLYHDR;
        }
    } else return DIME_E_FORMAT;
    g->size = (dime_u16)(g->rowbytes * g->h);
    g->glyphs = g->index + 2 * g->count;
    return 0;
}

int ep_cellw(dime_char32 c, int nw, int ww, const dime_u8 *pw)
{
    if (c >= 0x80) return ww;
    return pw && c >= 0x20 ? pw[c - 0x20] : nw;
}

int ep_layout(const dime_char32 *cells, int n, int width, int nw, int ww, const dime_u8 *pw,
              int *rowstart, int maxrows)
{
    int i, rows = 0, x = 0;
    for (i = 0; i < n; i++) {
        int cw = ep_cellw(cells[i], nw, ww, pw);
        if (i == 0 || x + cw > width) {
            if (rows >= maxrows) return rows;
            rowstart[rows++] = i;
            x = 0;
        }
        x += cw;
    }
    return rows;
}
