/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * doskey.c - DOS 前端的按鍵對應與第 26 列內容（取自 DOSIME 2.3 res.c 的
 *            key_logic、cand_key、selkey、asc_key、draw_bar）
 *            key mapping and row-26 contents, from DOSIME 2.3.
 * ========================================================================== */
#include "doskey.h"

/* Shift + 標點 -> 全形 / shifted punctuation -> full width */
static const char punct_keys[] = "<>?:!\"()";
static const dime_u16 punct_uni[] = { 0xFF0C,0x3002,0xFF1F,0xFF1A,0xFF01,0x3001,0xFF08,0xFF09 };

static const dime_u8 sel_num_lbl[DIME_PAGE_MAX]  = { '1','2','3','4','5','6','7','8','9','0' };
static const dime_u8 sel_num_scan[DIME_PAGE_MAX] = { 0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B };
static const dime_u8 sel_a_lbl[DIME_PAGE_MAX]    = { 'a','s','d','f','g','h','j','k','l',';' };
static const dime_u8 sel_a_scan[DIME_PAGE_MAX]   = { 0x1E,0x1F,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27 };

/* 第 26 列的標籤 / labels */
static const dime_u16 lbl_bpmf[]   = { 0x3010, 0x6CE8, 0x97F3, 0x3011 };   /* 【注音】 Bopomofo */
static const dime_u16 lbl_en[]   = { 0x3010, 0x82F1, 0x6578, 0x3011 };   /* 【英數】 Latin letters */
static const dime_u16 lbl_cand[] = { 0x3010, 0x9078, 0x5B57, 0x3011 };   /* 【選字】 choose */
static const dime_u16 lbl_asc[]  = { 0x3010, 0x806F, 0x60F3, 0x3011 };   /* 【聯想】 associations */
static const dime_u16 lbl_add[]  = { 0x3010, 0x52A0, 0x8A5E, 0x3011 };   /* 【加詞】 phrase added */

/* 預設狀態：中文、Ctrl+Space 切換、數字選字 / defaults: Chinese on, Ctrl+Space toggles, digits select */
void dos_ime_init(dos_ime *d, dime_ctx *ctx)
{
    dime_u8 k;
    d->ctx = ctx;
    d->chinese = 1;
    d->togmask = 0x04;
    d->selmode = 0;
    d->big5ui = 1;
    d->info_eng = 0xFF;
    for (k = 0; k < DIME_PAGE_MAX; k++) { d->sellbl[k] = sel_num_lbl[k]; d->selscan[k] = sel_num_scan[k]; }
}

/* 改用 asdfghjkl; 選字 / select with asdfghjkl; instead */
void dos_ime_set_asdf(dos_ime *d)
{
    dime_u8 k;
    if (d->bpmflay) return;                   /* 26 鍵排列的字母都拿去組字，選字只能用數字 / letters are taken */
    d->selmode = 1;
    for (k = 0; k < DIME_PAGE_MAX; k++) { d->sellbl[k] = sel_a_lbl[k]; d->selscan[k] = sel_a_scan[k]; }
}

/* 注音鍵盤排列：0 大千、1 倚天 26 鍵、2 許氏；26 鍵排列會關掉 /A。
   Bopomofo layout: 0 standard, 1 ETen 26-key, 2 Hsu; the 26-key layouts turn /A off. */
void dos_ime_set_layout(dos_ime *d, dime_u8 layout)
{
    dime_u8 k;
    if (layout > DIME_BPMF_HSU) return;
    d->bpmflay = layout;
    dime_set_bpmf_layout(d->ctx, layout);
    if (layout) {
        d->selmode = 0;
        for (k = 0; k < DIME_PAGE_MAX; k++) { d->sellbl[k] = sel_num_lbl[k]; d->selscan[k] = sel_num_scan[k]; }
    }
}

/* 選字鍵 -> 本頁序號，不是回傳 -1。數字模式也接受數字鍵盤（看字元）；
   其餘比對掃描碼，所以 Shift 狀態下也能用。
   Selection key to position on the page, -1 if it is none.  Digits also match by character, which
   covers the keypad; otherwise scan codes are compared, so Shift does not matter. */
static int selkey(const dos_ime *d, dime_u16 ax)
{
    dime_u8 al = (dime_u8)ax, ah = (dime_u8)(ax >> 8), k;
    if (al < 0x20 || al == 0xE0) return -1;
    if (!d->selmode && al >= '0' && al <= '9') return al == '0' ? 9 : al - '1';
    for (k = 0; k < DIME_PAGE_MAX; k++)
        if (ah == d->selscan[k]) return k;
    return -1;
}

/* 延伸鍵（方向鍵等）沒有字元 / extended keys such as arrows carry no character */
static int is_ext(dime_u8 al) { return al == 0 || al == 0xE0; }

/* 選字清單開著：選字鍵、Enter、Esc、Space、翻頁；其他鍵也送進去（核心會用掉）。
   While a selection list is open: selection keys, Enter, Esc, Space and paging; other keys go in too, and the
   core consumes them. */
static dime_u16 cand_list_key(dos_ime *d, dime_u16 ax, const dime_cands *cl)
{
    dime_u8 al = (dime_u8)ax, ah = (dime_u8)(ax >> 8);
    int b = selkey(d, ax);
    if (b >= 0) return dime_select(d->ctx, (dime_u16)(cl->first + b));
    if (al == 0x0D) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ENTER);
    if (al == 0x1B) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ESC);
    if (al == ' ')  return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_SPACE);
    if (is_ext(al)) {
        switch (ah) {
        case 0x51: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_PGDN);
        case 0x4D: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_RIGHT);
        case 0x50: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_DOWN);
        case 0x49: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_PGUP);
        case 0x4B: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_LEFT);
        case 0x48: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_UP);
        }
    }
    return dime_feed(d->ctx, DIME_EV_OTHER, 0);
}

/* 兩套式：a–z -> 相容字母編號；第二列是 Shift（只有 QWERTOP 不同）/ 2-beolsik layout */
static const dime_u8 hg_key[2][26] = {
    { 16,47,25,22, 6, 8,29,38,32,34,30,50,48,43,31,35,17, 0, 3,20,36,28,23,27,42,26 },
    { 16,47,25,22, 7, 8,29,38,32,34,30,50,48,43,33,37,18, 1, 3,21,36,28,24,27,42,26 } };

/* 目前引擎的資料，換引擎時才重讀（要讀字表）/ current engine's info, re-read only after a switch since it costs a table read */
static const dime_engine_info *cur_info(dos_ime *d)
{
    dime_u8 e = dime_get_engine(d->ctx);
    if (d->info_eng != e) {
        dime_engine_info_get(d->ctx, e, &d->info);
        d->info_eng = e;
    }
    return &d->info;
}

/* c 是表格的第幾個選字鍵，不是就 -1 / which of the table's selection keys c is, or -1 */
static int tab_selkey(const dime_engine_info *in, dime_u8 c)
{
    dime_u8 k;
    for (k = 0; k < in->nsel; k++)
        if (in->selkeys[k] == c) return k;
    return -1;
}

/* 方向鍵和翻頁鍵的掃描碼 / scan codes of arrows and paging keys */
static dime_u16 nav_key(dos_ime *d, dime_u8 ah)
{
    switch (ah) {
    case 0x4B: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_LEFT);
    case 0x4D: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_RIGHT);
    case 0x51: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_PGDN);
    case 0x50: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_DOWN);
    case 0x49: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_PGUP);
    case 0x48: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_UP);
    }
    return dime_feed(d->ctx, DIME_EV_OTHER, 0);
}

/* 查表引擎（同 DOSIME 的 tab_key）/ table engine keys */
static dime_u16 table_key(dos_ime *d, dime_u16 ax, dime_u8 sh, const dime_cands *cl)
{
    dime_u8 al = (dime_u8)ax, ah = (dime_u8)(ax >> 8);
    const dime_engine_info *in = cur_info(d);
    if (cl->kind != DIME_CL_NONE) {
        dime_u8 lc = (dime_u8)((al >= 'A' && al <= 'Z') ? al | 0x20 : al);
        int b = al >= 0x20 ? tab_selkey(in, lc) : -1;
        if (b >= 0) return dime_select(d->ctx, (dime_u16)(cl->first + b));
        if (al == 0x0D) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ENTER);
        if (al == 0x1B) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ESC);
        if (al == ' ')  return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_SPACE);
        if (is_ext(al)) return nav_key(d, ah);
        if (al > ' ' && al < 0x80 && !(sh & 0x0C))          /* 轉換中直接打下一個假名 / typing on during conversion */
            return dime_feed(d->ctx, DIME_EV_SYMBOL, al);
        return dime_feed(d->ctx, DIME_EV_OTHER, 0);
    }
    if ((sh & 0x0C) || is_ext(al)) return dime_feed(d->ctx, DIME_EV_OTHER, 0);
    switch (al) {
    case 0x0D: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ENTER);
    case 0x1B: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ESC);
    case 0x08: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_BACKSPACE);
    case ' ':  return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_SPACE);
    }
    if (al < 0x80) return dime_feed(d->ctx, DIME_EV_SYMBOL, al);
    return dime_feed(d->ctx, DIME_EV_OTHER, 0);
}

/* 韓文兩套式（同 DOSIME 的 hg_key_）/ Hangul keys */
static dime_u16 hangul_key(dos_ime *d, dime_u16 ax, dime_u8 sh, const dime_cands *cl)
{
    dime_u8 al = (dime_u8)ax, ah = (dime_u8)(ax >> 8), lo = (dime_u8)(al | 0x20);
    const dime_engine_info *in = cur_info(d);
    if (al == 0x08) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_BACKSPACE);
    if (cl->kind != DIME_CL_NONE) {
        int b = al >= 0x20 ? tab_selkey(in, al) : -1;
        if (b >= 0) return dime_select(d->ctx, (dime_u16)(cl->first + b));
        if (al == 0x0D) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ENTER);
        if (al == 0x1B) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ESC);
        if (al == ' ')  return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_SPACE);
        if (is_ext(al) && (ah == 0x51 || ah == 0x50 || ah == 0x49 || ah == 0x48)) return nav_key(d, ah);
        return dime_feed(d->ctx, DIME_EV_OTHER, 0);
    }
    if (ax == 0x4300) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_CONVERT);   /* F9 */
    if (al == 0x1B) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ESC);
    if ((sh & 0x0C) || !(lo >= 'a' && lo <= 'z')) return dime_feed(d->ctx, DIME_EV_OTHER, 0);
    return dime_feed(d->ctx, DIME_EV_SYMBOL, 0x3131u + hg_key[(sh & 3) ? 1 : 0][lo - 'a']);
}

/* 一個 BIOS 按鍵（ax = 掃描碼<<8 | 字元，sh = BIOS 的 Shift 狀態）的入口：先看切換鍵，再依引擎分派
   Entry point for a BIOS key (ax = scan code<<8 | character, sh = BIOS shift state): switch keys first,
   then by engine */
dime_u16 dos_key(dos_ime *d, dime_u16 ax, dime_u8 sh)
{
    dime_u8 al = (dime_u8)ax, ah = (dime_u8)(ax >> 8), k;
    dime_cands cl;

    if (al == ' ' && (sh & 0x04) && (sh & 0x03) && dime_engine_count(d->ctx) > 1) {
        dime_u8 n = dime_engine_count(d->ctx);
        d->chinese = 1;                     /* Ctrl+Shift+Space：換輸入法 / cycle */
        return dime_set_engine(d->ctx, (dime_u8)((dime_get_engine(d->ctx) + 1) % n));
    }
    if (al == ' ' && (sh & d->togmask)) {   /* 中英切換 / toggle */
        dime_u16 r = d->chinese ? dime_commit(d->ctx) : 0;
        d->chinese ^= 1;
        return (dime_u16)(r | DIME_R_CONSUMED | DIME_R_PREEDIT);
    }
    if (!d->chinese) return 0;

    dime_get_candidates(d->ctx, &cl);
    switch (cur_info(d)->kind) {
    case DIME_KIND_TABLE:  return table_key(d, ax, sh, &cl);
    case DIME_KIND_HANGUL: return hangul_key(d, ax, sh, &cl);
    }
    if (cl.kind == DIME_CL_SELECT) return cand_list_key(d, ax, &cl);
    if (cl.kind == DIME_CL_ASSOC && (sh & 0x03)) {      /* Shift+選字鍵 / pick */
        int b = selkey(d, ax);
        if (b >= 0) return dime_select(d->ctx, (dime_u16)(cl.first + b));
    }

    if ((sh & 0x08) && al == 0 && ah >= 0x79 && ah <= 0x7F)   /* Alt+2..Alt+8：加詞 / add a phrase */
        return dime_feed(d->ctx, DIME_EV_KEY, (dime_char32)(DIME_KEY_ADD_PHRASE_2 + ah - 0x79));
    if (sh & 0x0C) return dime_feed(d->ctx, DIME_EV_OTHER, 0);  /* 其他 Ctrl/Alt */
    if (is_ext(al)) {
        switch (ah) {
        case 0x4B: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_LEFT);
        case 0x4D: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_RIGHT);
        case 0x47: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_HOME);
        case 0x4F: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_END);
        case 0x50: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_DOWN);
        case 0x48: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_UP);
        }
        /* 【聯想】的翻頁只認 al = 0 的 PgDn／PgUp（同 DOSIME）/ as DOSIME */
        if (al == 0 && ah == 0x51) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_PGDN);
        if (al == 0 && ah == 0x49) return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_PGUP);
        return dime_feed(d->ctx, DIME_EV_OTHER, DIME_OTHER_NAV);
    }
    if (sh & 0x03) {                        /* Shift + 標點 / punctuation */
        for (k = 0; punct_keys[k]; k++)
            if ((dime_u8)punct_keys[k] == al)
                return dime_feed(d->ctx, DIME_EV_LITERAL, punct_uni[k]);
        return dime_feed(d->ctx, DIME_EV_OTHER, 0);
    }
    if (al >= 'A' && al <= 'Z') al |= 0x20;
    switch (al) {
    case 0x0D: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ENTER);
    case 0x1B: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_ESC);
    case 0x08: return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_BACKSPACE);
    case ' ':  return dime_feed(d->ctx, DIME_EV_KEY, DIME_KEY_SPACE);
    }
    if (al < 0x80) return dime_feed(d->ctx, DIME_EV_BPMFKEY, al);   /* 排列由核心處理 / layout lives in the core */
    return dime_feed(d->ctx, DIME_EV_OTHER, 0);
}

/* ============================ 右端標記 / right-end mark ===================== */
dime_u8 dos_ime_set_mark(dos_ime *d, int on, dos_have_fn have, void *user)
{
    dime_char32 body[2];
    dime_u8 nb, i, n = 0;
    int wide;
    d->marklen = d->markcells = 0;
    if (!on) return 0;
    if (!have || have(user, 0x7950)) {                          /* 祐 */
        body[0] = 0x7950; nb = 1;
    } else if (have(user, 0x793A) && have(user, 0x53F3)) {      /* 示右：沒有「祐」時的替代 / stand-in when 祐 is missing */
        body[0] = 0x793A; body[1] = 0x53F3; nb = 2;
    } else return 0;
    /* on == 1：全形【】，缺字或 on == 2：半形 [] / on 1: full-width brackets unless missing; on 2: ASCII */
    wide = on == 1 && (!have || (have(user, 0x3010) && have(user, 0x3011)));
    d->mark[n++] = wide ? 0x3010 : '[';
    for (i = 0; i < nb; i++) d->mark[n++] = body[i];
    d->mark[n++] = wide ? 0x3011 : ']';
    d->marklen = n;
    for (i = 0; i < n; i++) d->markcells = (dime_u8)(d->markcells + (d->mark[i] < 0x80 ? 1 : 2));
    return d->markcells;
}

/* 右端標記的文字與字數 / text and length of the right-end mark */
dime_u8 dos_ime_mark(const dos_ime *d, const dime_char32 **s)
{
    *s = d->mark;
    return d->marklen;
}

/* ============================ 第 26 列 / row 26 ============================ */
typedef struct bar { dime_char32 *dst; dime_u8 *attr; dime_u8 a; dime_u16 n, cells, max; } bar;

/* 以下把第 26 列的內容逐字放進 bar；字寬以格計，放不下就停 / build row 26 in a bar, counting widths in cells and stopping when full */
static dime_u16 width(dime_char32 c) { return c < 0x80 ? 1 : 2; }

static void put(bar *b, dime_char32 c)
{
    if (b->cells + width(c) > b->max) { b->cells = b->max; return; }
    if (b->attr) b->attr[b->n] = b->a;
    b->dst[b->n++] = c;
    b->cells += width(c);
}

static void put16(bar *b, const dime_u16 *s, dime_u16 n) { while (n--) put(b, *s++); }
static void put32(bar *b, const dime_char32 *s, dime_u16 n) { while (n--) put(b, *s++); }

/* 放得下「空白＋標號＋n 格」嗎 / room for ' ' + label + n cells? */
static int room(const bar *b, dime_u16 n) { return b->cells + 2 + n <= b->max; }

/* n 個字共幾格 / cells taken by n characters */
static dime_u16 cells_of(const dime_char32 *s, dime_u8 n)
{
    dime_u16 w = 0;
    while (n--) w += width(*s++);
    return w;
}

/* 選字鍵的提示，前面空一格 / a selection key hint after a blank */
static void put_label(bar *b, dime_u8 c) { put(b, ' '); b->a = DOS_A_NUM; put(b, c); b->a = DOS_A_BAR; }

/* preedit：RAW 段（輸入中的注音、字根）用 A_BPMF，ACTIVE 段（讀音、組字中的音節）用 A_CUR；
   注音引擎沒有 RAW 段時，游標後的第一個字用 A_CUR（同 DOSIME）。
   Preedit: RAW segments (what is being typed) use A_BPMF and ACTIVE ones (a reading, a pending
   syllable) A_CUR.  When the phrase engine has no RAW segment, the character after the cursor gets
   A_CUR, as in DOSIME. */
static void put_preedit(bar *b, const dime_preedit *pe, int phrase)
{
    dime_u16 k, s;
    int raw = 0;
    for (s = 0; s < pe->nseg; s++) if (pe->seg[s].kind == DIME_SEG_RAW) raw = 1;
    for (k = 0; k < pe->len; k++) {
        b->a = DOS_A_BAR;
        for (s = 0; s < pe->nseg; s++)
            if (k >= pe->seg[s].start && k < pe->seg[s].start + pe->seg[s].len) {
                if (pe->seg[s].kind == DIME_SEG_RAW) b->a = phrase ? DOS_A_BPMF : DOS_A_BPMF;
                if (pe->seg[s].kind == DIME_SEG_ACTIVE) b->a = DOS_A_CUR;
            }
        if (phrase && !raw && k == pe->caret) b->a = DOS_A_CUR;
        put(b, pe->text[k]);
    }
    b->a = DOS_A_BAR;
}

/* 加上【】的標籤 / a label in brackets */
static void bracketed(bar *b, const dime_char32 *s, dime_u8 n)
{
    if (!n) return;
    put(b, 0x3010); put32(b, s, n); put(b, 0x3011);     /* 【…】 */
}

/* 產生第 26 列的字與顏色，回傳字數；不含右端標記 / characters and attributes of row 26, without the right-end mark; returns the count */
dime_u16 dos_bar(dos_ime *d, dime_char32 *dst, dime_u8 *attr)
{
    bar b;
    dime_cands cl;
    const dime_char32 *t;
    dime_u8 len, k;
    const dime_engine_info *in = cur_info(d);
    b.dst = dst; b.attr = attr; b.a = DOS_A_BAR; b.n = 0; b.cells = 0;
    b.max = (dime_u16)(DOS_BARCELLS - (d->markcells ? d->markcells + 1 : 0));   /* 標記和前面隔一格 / one-cell gap */
    dime_get_candidates(d->ctx, &cl);
    if (d->chinese && in->kind != DIME_KIND_PHRASE) {   /* 查表引擎、韓文 / table engines */
        if (cl.kind != DIME_CL_NONE) {
            dime_u8 n = in->nsel < cl.count ? in->nsel : cl.count;
            bracketed(&b, cl.label, cl.label_len);
            b.a = DOS_A_CUR; put32(&b, cl.reading, cl.reading_len); b.a = DOS_A_BAR;
            for (k = 0; k < n; k++) {
                const dime_char32 *v = dime_candidate(d->ctx, (dime_u16)(cl.first + k), &len);
                if (!room(&b, cells_of(v, len))) break;
                put_label(&b, (dime_u8)in->selkeys[k]);
                put32(&b, v, len);
            }
        } else {
            dime_preedit pe;
            bracketed(&b, in->label, in->label_len);
            put(&b, ' ');
            dime_get_preedit(d->ctx, &pe);
            put_preedit(&b, &pe, 0);
        }
    } else if (d->chinese && cl.kind != DIME_CL_NONE) {
        put16(&b, cl.kind == DIME_CL_ASSOC ? lbl_asc : lbl_cand, 4);
        for (k = 0; k < cl.count; k++) {
            const dime_char32 *v = dime_candidate(d->ctx, (dime_u16)(cl.first + k), &len);
            if (!room(&b, cells_of(v, len))) break;
            put_label(&b, d->sellbl[k]);
            put32(&b, v, len);
        }
    } else if (d->chinese && dime_get_status(d->ctx, &t, &len) == DIME_ST_PHRASE_ADDED) {
        put16(&b, lbl_add, 4);
        put(&b, ' ');
        b.a = DOS_A_NUM; put32(&b, t, len); b.a = DOS_A_BAR;
    } else {
        if (!d->chinese && !d->big5ui) {
            const char *en = "[EN]    ";
            while (*en) put(&b, (dime_u8)*en++);
        } else put16(&b, d->chinese ? lbl_bpmf : lbl_en, 4);
        put(&b, ' ');
        if (d->chinese) {
            dime_preedit pe;
            dime_get_preedit(d->ctx, &pe);
            put_preedit(&b, &pe, 1);
        }
    }
    return b.n;
}
