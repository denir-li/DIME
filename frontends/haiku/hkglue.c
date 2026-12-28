/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * hkglue.c - Haiku 前端的純 C 部分 / portable part of the Haiku frontend
 *
 * 按鍵：Haiku 的 B_KEY_DOWN 欄位 -> EFI 形式 -> efikey.c -> doskey.c（三個前端共用的對應）。
 * 組字：dime 的 preedit 用 inline 組字顯示（be:string、be:clause_*、be:selection），
 * 送出的字是 be:confirmed 的 CHANGED，接著 STOPPED。
 * ========================================================================== */
#include "hkglue.h"
#include "efikey.h"

/* 公開函式的說明在 hkglue.h / public functions are described in hkglue.h */
int hk_utf8(dime_char32 c, char *o)
{
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) {
        o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | ((c >> 6) & 63)); o[2] = (char)(0x80 | (c & 63));
        return 3;
    }
    o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | ((c >> 12) & 63));
    o[2] = (char)(0x80 | ((c >> 6) & 63)); o[3] = (char)(0x80 | (c & 63));
    return 4;
}

void hk_init(hk_ime *h, dime_ctx *ctx, hk_emit_fn emit, void *user)
{
    dos_ime_init(&h->dos, ctx);
    h->ctx = ctx;
    h->active = 0;
    h->emit = emit;
    h->user = user;
}

/* 沒有內容的事件（開始、結束）/ an event without text: start or stop */
static void ev_simple(hk_ime *h, int op)
{
    hk_event e;
    e.op = op; e.str = ""; e.len = 0; e.confirmed = 0; e.nclause = 0; e.sel0 = e.sel1 = 0;
    h->emit(h->user, &e);
}

/* 送出的字：CHANGED(confirmed) + STOPPED / committed text */
static void flush_commit(hk_ime *h)
{
    dime_char32 c[DIME_COMMIT_MAX];
    dime_u16 n, k;
    int len = 0;
    while ((n = dime_take_commit(h->ctx, c, DIME_COMMIT_MAX)) != 0)
        for (k = 0; k < n && len + 4 < (int)sizeof h->buf; k++) len += hk_utf8(c[k], h->buf + len);
    if (!len) return;
    if (!h->active) ev_simple(h, HK_STARTED);
    {
        hk_event e;
        e.op = HK_CHANGED; e.str = h->buf; e.len = len; e.confirmed = 1;
        e.nclause = 1; e.cstart[0] = 0; e.cend[0] = len; e.sel0 = e.sel1 = len;
        h->emit(h->user, &e);
    }
    ev_simple(h, HK_STOPPED);
    h->active = 0;
}

/* 組字中的內容：有就 CHANGED（沒開始先 STARTED），沒有了就清空並 STOPPED
   Composition: CHANGED when there is some, after STARTED if new; cleared and STOPPED once it is gone */
static void show_preedit(hk_ime *h)
{
    dime_preedit pe;
    hk_event e;
    int off[DIME_PRE_MAX_HK + 1], len = 0, k, s;
    dime_get_preedit(h->ctx, &pe);
    if (!h->dos.chinese) pe.len = 0;
    if (!pe.len) {
        if (h->active) {
            e.op = HK_CHANGED; e.str = ""; e.len = 0; e.confirmed = 0; e.nclause = 0; e.sel0 = e.sel1 = 0;
            h->emit(h->user, &e);
            ev_simple(h, HK_STOPPED);
            h->active = 0;
        }
        return;
    }
    for (k = 0; k < pe.len && k < DIME_PRE_MAX_HK; k++) { off[k] = len; len += hk_utf8(pe.text[k], h->buf + len); }
    off[k] = len;
    if (!h->active) { ev_simple(h, HK_STARTED); h->active = 1; }
    e.op = HK_CHANGED; e.str = h->buf; e.len = len; e.confirmed = 0;
    e.nclause = 0;
    for (s = 0; s < pe.nseg && e.nclause < HK_MAXCLAUSE; s++) {
        int a = pe.seg[s].start, b = pe.seg[s].start + pe.seg[s].len;
        if (a > k) a = k;
        if (b > k) b = k;
        e.cstart[e.nclause] = off[a]; e.cend[e.nclause] = off[b]; e.nclause++;
    }
    if (!e.nclause) { e.cstart[0] = 0; e.cend[0] = len; e.nclause = 1; }
    e.sel0 = e.sel1 = off[pe.caret < k ? pe.caret : k];
    h->emit(h->user, &e);
}

/* Haiku 按鍵 -> EFI 形式（掃描碼、字元、shift 狀態）/ Haiku key -> EFI-style key */
static dime_u16 to_bios(int byte, int raw, int key, unsigned mods, dime_u8 *sh)
{
    dime_u32 shift = 0x80000000UL;
    dime_u16 scan = 0, uc = 0;
    if (mods & HK_SHIFT) shift |= 0x02;
    if (mods & HK_CONTROL) shift |= 0x08;
    if (mods & HK_COMMAND) shift |= 0x20;
    if ((mods & HK_CONTROL) && raw >= 0x20 && raw < 0x7F) uc = (dime_u16)raw;   /* Ctrl+字元 */
    else switch (byte) {
    case 0x1C: scan = 0x04; break;  case 0x1D: scan = 0x03; break;     /* ← → */
    case 0x1E: scan = 0x01; break;  case 0x1F: scan = 0x02; break;     /* ↑ ↓ */
    case 0x01: scan = 0x05; break;  case 0x04: scan = 0x06; break;     /* Home End */
    case 0x0B: scan = 0x09; break;  case 0x0C: scan = 0x0A; break;     /* PgUp PgDn */
    case 0x05: scan = 0x07; break;  case 0x7F: scan = 0x08; break;     /* Ins Del */
    case 0x1B: scan = 0x17; break;                                     /* Esc */
    case 0x0A: uc = 0x0D; break;                                       /* Enter */
    case 0x10:                                                         /* 功能鍵 / function key */
        if (key >= 0x02 && key <= 0x0D) scan = (dime_u16)(0x0B + key - 0x02);
        break;
    default:
        if (byte > 0 && byte < 0x80) uc = (dime_u16)((mods & HK_COMMAND) && raw > 0 && raw < 0x80 ? raw : byte);
    }
    return efi_to_bios(scan, uc, shift, sh);
}

int hk_key(hk_ime *h, int byte, int raw_char, int key, unsigned modifiers)
{
    dime_u8 sh;
    dime_u16 ax = to_bios(byte, raw_char, key, modifiers, &sh), r;
    r = ax ? dos_key(&h->dos, ax, sh) : 0;
    flush_commit(h);
    show_preedit(h);
    return (r & DIME_R_CONSUMED) != 0;
}

void hk_deactivate(hk_ime *h)
{
    dime_commit(h->ctx);
    flush_commit(h);
    show_preedit(h);
}

int hk_candidate_row(hk_ime *h, int k, char *label, char *text, int textmax)
{
    dime_cands cl;
    dime_engine_info in;
    const dime_char32 *v;
    dime_u8 n, j;
    int len = 0;
    dime_get_candidates(h->ctx, &cl);
    if (!h->dos.chinese || cl.kind == DIME_CL_NONE || k >= cl.count) return 0;
    dime_engine_info_get(h->ctx, dime_get_engine(h->ctx), &in);
    if (in.kind != DIME_KIND_PHRASE) {
        if (k >= in.nsel) return 0;
        label[0] = (char)in.selkeys[k];
    } else label[0] = (char)h->dos.sellbl[k];
    label[1] = 0;
    v = dime_candidate(h->ctx, (dime_u16)(cl.first + k), &n);
    for (j = 0; j < n && len + 5 < textmax; j++) len += hk_utf8(v[j], text + len);
    text[len] = 0;
    return 1;
}

dime_char32 hk_state_char(hk_ime *h)
{
    dime_engine_info in;
    if (!h->dos.chinese) return 0x82F1;                                 /* 英 */
    if (dime_engine_info_get(h->ctx, dime_get_engine(h->ctx), &in) < 0 ||
        in.kind == DIME_KIND_PHRASE || !in.label_len) return 0x6CE8;    /* 注 */
    /* 「正體倉頡」「海峰五筆」這類名稱跳過前面兩個字 / skip a two-character qualifier */
    if (in.label_len > 2 && ((in.label[0] == 0x6B63 && in.label[1] == 0x9AD4) ||
                             (in.label[0] == 0x6D77 && in.label[1] == 0x5CF0))) return in.label[2];
    return in.label[0];
}
