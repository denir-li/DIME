/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dime_table.c - 查表引擎（.cin）、假名轉漢字（辭書／Mozc 詞頻）、韓文兩套式
 *                table engine, kana-kanji conversion, Hangul 2-beolsik
 *
 * 由 DOSIME 2.3 移植，行為相同（tests/difftest.py 比對）。
 * 原本以 Shift_JIS／EUC-KR 位元組運算的地方改成 Unicode：
 *   平假名 U+3041–U+3093、ー U+30FC、片假名 = 平假名 + 60h；
 *   韓文音節 = U+AC00 + (初聲 x 21 + 中聲) x 28 + 終聲，KS X 1001 有沒有這個音節
 *   改問前端的 can_output。
 * Ported from DOSIME 2.3 with identical behaviour (checked by tests/difftest.py).  Byte
 * arithmetic on Shift_JIS and EUC-KR became Unicode arithmetic: hiragana U+3041-U+3093, the
 * long mark U+30FC, katakana = hiragana + 60h; a Hangul syllable is U+AC00 + (initial x 21 +
 * vowel) x 28 + final.  Whether KS X 1001 has a syllable is asked through can_output.
 *
 * 三種用法共用這個檔 / three uses share this file:
 *   - 一般表格：tkey 累積字根，查到的字直接送出。
 *     Plain tables: keys collect in tkey and the character found is committed.
 *   - 有轉換表（aux）：打出的假名先進 rbuf，按 Space 才分段轉換成漢字。
 *     With a converter (aux): kana go to rbuf first; Space cuts them up and converts them.
 *   - 韓文：hg_l、hg_v、hg_t 組成一個音節，不用字根表。
 *     Hangul: hg_l, hg_v and hg_t build one syllable without any key table.
 * ========================================================================== */
#include "dime_int.h"

#define TB  (*(dime_tb_scratch *)ctx->scr)      /* 查表引擎的暫存區 / this engine's scratch area */
/* 分詞結果的種類 / kinds of segment */
#define S_UNK  0                                /* 不認得 / unknown */
#define S_WORD 1                                /* 要選字的詞 / a word to convert */
#define S_FUNC 2                                /* 助詞等，照假名送出 / particles, kept in kana */
#define U_CHOON 0x30FCu                         /* ー */

/* 目前的引擎、它的字表、它的轉換表（沒有是 0）/ current engine, its table, its converter or 0 */
static const dime_eng *cureng(const dime_ctx *ctx) { return &ctx->eng[ctx->cureng]; }
static const dime_tab *curtab(const dime_ctx *ctx) { return &ctx->tabs[cureng(ctx)->tab]; }
static const dime_tab *convtab(const dime_ctx *ctx)
{
    return cureng(ctx)->aux == 0xFF ? 0 : &ctx->tabs[cureng(ctx)->aux];
}

/* ============================ 中繼資料 / metadata ========================== */
/* 字根名稱：ASCII 鍵 c -> 最多 2 字，回傳字數（0 = 不是輸入鍵）/ key name */
static dime_u8 key_name(dime_ctx *ctx, const dime_tab *t, dime_u8 c, dime_char32 *out)
{
    dime_u8 b[4];
    if (c >= 0x80 || dime_read(ctx, t, 120 + 4 * (dime_u32)c, 4, b)) return 0;
    if (!dime_rd16(b, t->big)) return 0;
    return dime_utf16_decode(b, (dime_u16)(dime_rd16(b + 2, t->big) ? 2 : 1), t->big, out, 2);
}

/* c 是不是這個表格的輸入鍵 / is c an input key of this table? */
static int is_key(dime_ctx *ctx, const dime_tab *t, dime_u8 c)
{
    dime_char32 n[2];
    return key_name(ctx, t, c, n) != 0;
}

/* 名稱或選字標籤（+84 或 +102）/ a label from the metadata block */
static dime_u8 meta_label(dime_ctx *ctx, const dime_tab *t, dime_u16 off, dime_char32 *out)
{
    dime_u8 b[18];
    if (dime_read(ctx, t, off, 18, b)) return 0;
    return dime_utf16_decode(b + 2, b[0] > 8 ? 8 : b[0], t->big, out, 8);
}

/* 候選清單的標籤（例如「候補」）/ label of the candidate list */
static void set_cllabel(dime_ctx *ctx, const dime_tab *t)
{
    ctx->cllabel_len = meta_label(ctx, t, 102, ctx->cllabel);
}

/* ============================ 查表 / lookup ================================ */
/* 第 i 個條目（鍵 + u32 值位移）讀進 TB.ent；0 = 成功 / read entry i, key plus u32 value offset, into TB.ent; 0 = ok */
static int tab_entry(dime_ctx *ctx, const dime_tab *t, dime_u32 i)
{
    return dime_read(ctx, t, t->b + dime_mul32x16(i, (dime_u16)(t->K + 4)),
                     (dime_u16)(t->K + 4), TB.ent);
}

/* 逐位元組比較，和字表的排序相同 / bytewise compare, the order the table is sorted in */
static int kcmp(const dime_u8 *a, const dime_u8 *b, dime_u16 n)
{
    while (n--) {
        if (*a != *b) return *a < *b ? -1 : 1;
        a++; b++;
    }
    return 0;
}

/* 第一個鍵 >= key（補 0 到 K）的條目 / first entry whose key >= key */
static dime_u32 tab_lower(dime_ctx *ctx, const dime_tab *t, const dime_u8 *key)
{
    dime_u32 lo = 0, hi = t->a;
    while (lo < hi) {
        dime_u32 mid = (lo + hi) >> 1;
        if (tab_entry(ctx, t, mid)) return t->a;             /* 讀不到就當作沒有 / unreadable: not found */
        if (kcmp(TB.ent, key, t->K) < 0) lo = mid + 1; else hi = mid;
    }
    return lo;
}

/* 值區位移 vo 的文字（UTF-16 解碼成 UTF-32）/ text at offset vo of the value area, decoded */
static void read_value(dime_ctx *ctx, const dime_tab *t, dime_u32 vo, dime_char32 *v, dime_u8 *n)
{
    dime_u8 b[2 * 16], u;
    *n = 0;
    if (dime_read(ctx, t, t->c + vo, 1, &u)) return;       /* 先讀長度，不讀過檔尾 / length first, so as not to read past the end */
    if (u > 16) u = 16;
    if (u && dime_read(ctx, t, t->c + vo + 1, (dime_u16)(2 * u), b)) return;
    *n = dime_utf16_decode(b, u, t->big, v, DIME_CAND_LEN);
}

/* 查 key[0..n)（key 為 DIME_MAXKEY 位元組、補 0）：完全相符的放進候選字；
   回傳 1 表示還有更長的鍵以它開頭。
   Look up key[0..n), a buffer of DIME_MAXKEY bytes padded with 0.  Exact matches become candidates;
   returns 1 when longer keys begin with it. */
static int tab_find(dime_ctx *ctx, const dime_tab *t, const dime_u8 *key, dime_u16 n)
{
    dime_u32 i;
    int ext = 0;
    ctx->ncand = 0;
    for (i = tab_lower(ctx, t, key); i < t->a; i++) {
        dime_char32 v[DIME_CAND_LEN];
        dime_u8 vn;
        if (tab_entry(ctx, t, i)) break;
        if (dime_memcmp(TB.ent, key, n)) break;              /* 前綴不同 / prefix differs */
        if (n < t->K && TB.ent[n]) { ext = 1; break; }        /* 更長的鍵 / longer key */
        read_value(ctx, t, dime_rd32(TB.ent + t->K, t->big), v, &vn);
        if (ctx->ncand < DIME_MAX_CAND) dime_cands_add(ctx, 0, 0, vn, v);
    }
    return ext;
}

/* 用已打的前 n 個字根查 / look up the first n keys typed */
static int tab_lookup(dime_ctx *ctx, const dime_tab *t, dime_u16 n)
{
    dime_memset(TB.kbuf, 0, DIME_MAXKEY);
    dime_memcpy(TB.kbuf, ctx->tkey, n);
    return tab_find(ctx, t, TB.kbuf, n);
}

/* 讀音 rbuf[off..off+len) -> UTF-16BE 鍵放在 kbuf / reading -> key */
static void reading_key(dime_ctx *ctx, dime_u8 off, dime_u8 len)
{
    dime_u8 k;
    dime_memset(TB.kbuf, 0, DIME_MAXKEY);
    for (k = 0; k < len && 2 * k + 1 < DIME_MAXKEY; k++) {
        TB.kbuf[2 * k] = (dime_u8)(ctx->rbuf[off + k] >> 8);
        TB.kbuf[2 * k + 1] = (dime_u8)ctx->rbuf[off + k];
    }
}

/* ============================ 假名轉漢字 / kana-kanji ====================== */
/* 全是平假名或長音符號 / all hiragana or the long mark? */
static int is_hira(const dime_char32 *v, dime_u8 n)
{
    while (n--) {
        if (!((*v >= 0x3041 && *v <= 0x3093) || *v == U_CHOON)) return 0;
        v++;
    }
    return 1;
}

/* 讀音緩衝區：全部送出；拿掉前 n 個 / reading buffer: commit all of it; drop the first n */
static void rb_flush(dime_ctx *ctx)
{
    dime_u8 k;
    for (k = 0; k < ctx->rbl; k++) dime_enq(ctx, ctx->rbuf[k]);
    ctx->rbl = 0;
}

static void rb_drop(dime_ctx *ctx, dime_u8 n)
{
    dime_u8 k;
    ctx->rbl -= n;
    for (k = 0; k < ctx->rbl; k++) ctx->rbuf[k] = ctx->rbuf[k + n];
}

/* 平假名轉片假名 / hiragana to katakana */
static void to_kata(dime_char32 *d, const dime_char32 *s, dime_u8 n)
{
    while (n--) {
        *d++ = (*s >= 0x3041 && *s <= 0x3096) ? *s + 0x60 : *s;
        s++;
    }
}

/* 關閉、開啟清單；convc 記清單是不是轉換結果 / close or open a list; convc tells whether it holds conversions */
static void close_list(dime_ctx *ctx)
{
    ctx->clkind = DIME_CL_NONE;
    ctx->convc = 0;
}

static void open_list(dime_ctx *ctx, dime_u8 kind)
{
    ctx->clkind = kind;
    ctx->cpage = 0;
}

static void convert(dime_ctx *ctx, const dime_tab *ct);

/* 選定第 b 個候選字。轉換結果：取代讀音的前一段，再接著轉換；假名：進讀音緩衝區；其他：直接送出。
   Settle candidate b.  A conversion replaces the front of the reading and the next piece is converted;
   kana go into the reading buffer; anything else is committed. */
static void tab_emit(dime_ctx *ctx, dime_u16 b)
{
    const dime_cand *c = &ctx->cands[b];
    dime_u16 k;
    if (ctx->convc) {                       /* 轉換結果：讀音前段換成候選字 / a conversion replaces the front of the reading */
        for (k = 0; k < c->vlen; k++) dime_enq(ctx, c->v[k]);
        rb_drop(ctx, ctx->convlen);
        close_list(ctx);
        ctx->lastch = 0;
        convert(ctx, convtab(ctx));         /* 接著轉換下一段 / next segment */
        return;
    } else if (convtab(ctx) && is_hira(c->v, c->vlen) && ctx->rbl + c->vlen <= DIME_RB_MAX) {
        for (k = 0; k < c->vlen; k++) ctx->rbuf[ctx->rbl++] = c->v[k];
    } else {
        rb_flush(ctx);                      /* 標點等：讀音先送出 / punctuation commits */
        for (k = 0; k < c->vlen; k++) dime_enq(ctx, c->v[k]);
    }
    ctx->lastch = 0;
    ctx->tn = 0;
    ctx->clkind = DIME_CL_NONE;
}

/* ---- 自動分詞（辭書）/ segmentation with a plain dictionary ----
   成本：助詞 8、其他功能詞 9、2 個假名以上的詞 10、1 個假名的詞 16、不認得的單一假名 30；
   以は／を／へ結尾的詞 19；同分時優先用功能詞；連續不認得的假名合成一段。
   Costs: particles 8, other function words 9, words of two or more kana 10, words of one kana 16, an
   unknown kana 30, words ending in は, を or へ 19.  Ties go to function words, and a run of unknown
   kana forms one piece. */
static DIME_ROM dime_u8 fwords[] = {       /* 長度 + (碼位 - 3040h)；FFh 之前是助詞 / length, then code point - 3040h; particles come before FFh */
    1,0x2F, 1,0x0C, 1,0x52, 1,0x2B, 1,0x27, 1,0x2E, 1,0x28, 1,0x42, 1,0x38, 1,0x44, 1,0x0B,
    1,0x2D, 1,0x48, 0xFF,
    1,0x2A, 1,0x20, 1,0x1F, 1,0x26,
    2,0x0B,0x49, 2,0x3E,0x27, 2,0x48,0x4A, 2,0x27,0x19, 2,0x3E,0x19, 2,0x11,0x29,
    2,0x2E,0x27, 2,0x17,0x26, 2,0x04,0x4B, 2,0x2A,0x04,
    3,0x27,0x17,0x1F, 3,0x3E,0x17,0x1F, 3,0x3E,0x1B,0x53, 3,0x04,0x3E,0x19,
    3,0x26,0x04,0x4B, 3,0x26,0x04,0x1F,
    4,0x27,0x17,0x47,0x06, 4,0x0F,0x20,0x15,0x04, 0 };

/* rbuf[off..off+len) 是功能詞就回傳成本，不是回傳 0 / cost if this is a function word, else 0 */
static dime_u8 fw_cost(dime_ctx *ctx, dime_u8 off, dime_u8 len)
{
    const dime_u8 *p = fwords;
    dime_u8 c = 8, k;
    while (*p) {
        if (*p == 0xFF) { c = 9; p++; continue; }
        if (*p == len) {
            for (k = 0; k < len && ctx->rbuf[off + k] == 0x3040u + p[1 + k]; k++)
                ;
            if (k == len) return c;
        }
        p += *p + 1;
    }
    return 0;
}

/* bit0 = 有完全相符的鍵，bit1 = 有鍵以它開頭 / exact entry, some entry starts with it */
static dime_u8 dict_probe(dime_ctx *ctx, const dime_tab *ct, dime_u8 off, dime_u8 len)
{
    dime_u32 i;
    dime_u8 r = 0;
    reading_key(ctx, off, len);
    i = tab_lower(ctx, ct, TB.kbuf);
    if (i < ct->a && !tab_entry(ctx, ct, i)) {
        if (!dime_memcmp(TB.ent, TB.kbuf, (dime_u16)(2 * len))) r = 2;
        if (!dime_memcmp(TB.ent, TB.kbuf, ct->K)) r |= 1;
    }
    return r;
}

/* 由後往前算每個位置到結尾的最小成本，回傳第一段的長度（字）與種類。
   Work backwards for the least cost from each position to the end; returns the first piece's length in
   characters and its kind. */
static dime_u8 segment(dime_ctx *ctx, const dime_tab *ct, dime_u8 *kind)
{
    dime_u8 n = ctx->rbl, i, L, m;
    TB.best[n] = 0;
    for (i = n; i-- > 0; ) {
        dime_u8 cst[9], ty[9], pre = 1;
        m = n - i > 8 ? 8 : (dime_u8)(n - i);
        for (L = 1; L <= m; L++) {
            dime_u8 f = fw_cost(ctx, i, L), d = 0;
            if (pre) { d = dict_probe(ctx, ct, i, L); if (!(d & 2)) pre = 0; }
            cst[L] = 0; ty[L] = S_UNK;
            if (f) { cst[L] = f; ty[L] = S_FUNC; }
            else if (d & 1) {
                dime_char32 z = ctx->rbuf[i + L - 1];
                cst[L] = L > 1 ? 10 : 16; ty[L] = S_WORD;
                if (L > 1 && (z == 0x306F || z == 0x3092 || z == 0x3078)) cst[L] = 19;  /* は を へ */
            }
            else if (L == 1) cst[L] = 30;
        }
        TB.best[i] = 0xFFFF;
        for (L = m; L >= 1; L--) {
            dime_u16 c;
            if (!cst[L]) continue;
            c = (dime_u16)(cst[L] + TB.best[i + L]);
            if (c < TB.best[i] || (c == TB.best[i] && ty[L] == S_FUNC)) {
                TB.best[i] = c; TB.len[i] = L; TB.typ[i] = ty[L];
            }
        }
    }
    L = TB.len[0];
    if (TB.typ[0] == S_UNK)
        while (L < n && L < DIME_MAXKEY / 2 && TB.typ[L] == S_UNK) L += TB.len[L];
    if (L > DIME_MAXKEY / 2) L = DIME_MAXKEY / 2;
    *kind = TB.typ[0];
    return L;
}

/* ---- Mozc 轉換表：向後 Viterbi / Mozc table, backward Viterbi ----
   每個詞有自己的成本和左、右類別；相鄰兩詞另加連接成本 M[前詞右類別 * nc + 後詞左類別]。
   Each word has a cost plus left and right classes; neighbours add the connection cost
   M[right class of the first * nc + left class of the second]. */
/* 把連接矩陣讀進暫存區；切換引擎或暫存區搬動後要重做
   Load the connection matrix into scratch; needed again after an engine switch or a scratch move */
static void mz_load(dime_ctx *ctx)
{
    const dime_tab *ct = convtab(ctx);
    TB.mz_ready = 0;
    TB.mz_cur = 0xFFFFFFFFUL;
    if (!ct || ct->kind != DIME_TK_MOZC || ct->p[0] > 64) return;
    if (!dime_read(ctx, ct, ct->d, (dime_u16)(ct->p[0] * ct->p[0]), TB.M)) TB.mz_ready = 1;
}

/* 讀音編成 8 位元組的讀音碼（見 docs/TABLES.md 第 6 節）/ encode a reading as 8 code bytes, see docs/TABLES.md section 6 */
static void mz_code(dime_ctx *ctx, dime_u8 *k, dime_u8 off, dime_u8 len)
{
    dime_u8 j;
    dime_memset(k, 0, 8);
    for (j = 0; j < len; j++)
        k[j] = (dime_u8)(ctx->rbuf[off + j] == U_CHOON ? 0x54 : ctx->rbuf[off + j] - 0x3040);
}

/* 一個候選的長度；FEh、FFh 不帶文字 / size of one candidate; FEh and FFh carry no text */
static dime_u16 cand_size(const dime_u8 *q) { return (dime_u16)(4 + (q[3] >= 0xFE ? 0 : 2 * q[3])); }

/* 位移 o 的記錄完整而且在範圍內就回傳下一筆的位移，否則 0（字表可能損壞）。
   Offset of the next record if the one at o is sound, else 0: a damaged table must not
   lead outside the buffers. */
static dime_u16 mz_check(const dime_u8 *blk, dime_u16 o, dime_u8 nc)
{
    dime_u8 n = blk[o];
    if (n > 8 || o + 2 + n > DIME_MZ_BLK) return 0;
    o = (dime_u16)(o + 2 + n);
    for (n = blk[o - 1]; n; n--) {
        const dime_u8 *q = blk + o;
        if (o + 4 > DIME_MZ_BLK || q[1] >= nc || q[2] >= nc) return 0;
        o = (dime_u16)(o + cand_size(q));
        if (o > DIME_MZ_BLK) return 0;
    }
    return o;
}

/* 載入第 b 個區塊，從第一筆不正確的記錄截斷；讀不到回傳非 0
   Load block b, cut at the first unsound record; nonzero if unreadable */
static int mz_block(dime_ctx *ctx, const dime_tab *ct, dime_u32 b)
{
    dime_u8 e[12];
    dime_u16 o = 0, next;
    if (b == TB.mz_cur) return 0;
    TB.mz_cur = 0xFFFFFFFFUL;
    if (dime_read(ctx, ct, ct->b + dime_mul32x16(b, 12), 12, e) ||
        dime_read(ctx, ct, dime_rd32(e + 8, ct->big), DIME_MZ_BLK, TB.blk)) return 1;
    while (o < DIME_MZ_BLK && TB.blk[o]) {
        next = mz_check(TB.blk, o, ct->p[0]);
        if (!next) { TB.blk[o] = 0; break; }
        o = next;
    }
    TB.mz_cur = b;
    return 0;
}

/* 一筆記錄的長度（mz_block 已檢查過）/ size of a record already checked by mz_block */
static dime_u16 mz_rsize(const dime_u8 *p)
{
    const dime_u8 *q = p + 2 + p[0];
    dime_u8 n = q[-1];
    while (n--) q += cand_size(q);
    return (dime_u16)(q - p);
}

/* 查讀音碼：回傳記錄（在 blk 內）或 0；*pre = 有沒有讀音以它開頭。
   先在區塊索引二分搜尋，再逐筆掃區塊。
   Look up a reading code: returns its record inside blk, or 0; *pre tells whether any reading begins
   with it.  Binary search over the block index, then a scan of the block. */
static const dime_u8 *mz_probe(dime_ctx *ctx, const dime_u8 *k, dime_u8 n, dime_u8 *pre)
{
    const dime_tab *ct = convtab(ctx);
    dime_u8 f[8];
    dime_u32 lo = 0, hi = ct->a, b;
    while (lo < hi) {
        dime_u32 mid = (lo + hi) >> 1;
        if (dime_read(ctx, ct, ct->b + dime_mul32x16(mid, 12), 8, f)) { *pre = 0; return 0; }
        if (kcmp(f, k, 8) <= 0) lo = mid + 1; else hi = mid;
    }
    b = lo ? lo - 1 : 0;
    *pre = 0;
    for (; b < ct->a; b++) {
        const dime_u8 *p;
        if (mz_block(ctx, ct, b)) return 0;
        for (p = TB.blk; p < TB.blk + DIME_MZ_BLK && p[0]; p += mz_rsize(p)) {
            dime_u8 kk[8];
            int c;
            dime_memset(kk, 0, 8);
            dime_memcpy(kk, p + 1, p[0]);
            c = kcmp(kk, k, 8);
            if (!c) { *pre = 1; return p; }
            if (c > 0) { *pre = !dime_memcmp(kk, k, n); return 0; }
        }
    }
    return 0;
}

/* 向後 Viterbi：F[i*64+c] = 前一詞的右類別是 c 時，從 i 到結尾的最小成本。
   回傳第一段的長度，mz_j 是選中的候選（0xFF = 未知詞）。候選和讀音相同時種類是 S_FUNC。
   Backward Viterbi: F[i*64+c] is the least cost from i to the end when the previous word's right class
   is c.  Returns the length of the first piece; mz_j is the entry chosen, 0xFF for an unknown word.  An
   entry equal to its reading makes the kind S_FUNC. */
static dime_u8 mz_segment(dime_ctx *ctx, dime_u8 *kind)
{
    const dime_tab *ct = convtab(ctx);
    dime_u16 *F = TB.F;
    const dime_u8 *M = TB.M;
    dime_u8 nc = ct->p[0], bos = ct->p[1], eos = ct->p[2];
    dime_u8 n = ctx->rbl, i, L, c, k[8];
    dime_u16 best = 0xFFFF;
    if (n > DIME_MZ_N) n = DIME_MZ_N;
    for (c = 0; c < nc; c++) F[n * 64 + c] = M[c * nc + eos];
    TB.mz_L = 1; TB.mz_j = 0xFF;
    for (i = n; i-- > 0; ) {
        dime_u16 *Fi = F + i * 64;
        for (c = 0; c < nc; c++) Fi[c] = 0xFFFF;
        for (L = 1; L <= 8 && i + L <= n; L++) {
            dime_u8 pre, j, cnt, unk[4];
            const dime_u8 *p, *q = 0;
            mz_code(ctx, k, i, L);
            p = mz_probe(ctx, k, L, &pre);
            if (p) { q = p + 2 + p[0]; cnt = q[-1]; }
            else if (L == 1) {
                unk[0] = ct->p[5]; unk[1] = ct->p[3]; unk[2] = ct->p[4]; unk[3] = 0xFE;
                q = unk; cnt = 1;
            } else cnt = 0;
            for (j = 0; j < cnt; j++) {
                dime_u16 tail = (dime_u16)(q[0] + F[(i + L) * 64 + q[2]]);
                const dime_u8 *row = M + q[1];
                if (i == 0) {
                    dime_u16 v = (dime_u16)(row[bos * nc] + tail);
                    if (v < best) { best = v; TB.mz_L = L; TB.mz_j = p ? j : 0xFF; }
                } else {
                    for (c = 0; c < nc; c++) {
                        dime_u16 v = (dime_u16)(row[c * nc] + tail);
                        if (v < Fi[c]) Fi[c] = v;
                    }
                }
                q += cand_size(q);
            }
            if (!pre) break;
        }
    }
    *kind = S_UNK;
    if (TB.mz_j != 0xFF) {
        const dime_u8 *p, *q;
        dime_u8 pre, j;
        mz_code(ctx, k, 0, TB.mz_L);
        p = mz_probe(ctx, k, TB.mz_L, &pre);
        *kind = S_WORD;
        if (p && TB.mz_j < p[1 + p[0]]) {
            q = p + 2 + p[0];
            for (j = 0; j < TB.mz_j; j++) q += cand_size(q);
            if (q[3] == 0xFE) *kind = S_FUNC;
        }
    }
    return TB.mz_L;
}

/* 候選字：Viterbi 選的放第一個，其他照成本；最後附平假名、片假名
   Candidates: the one Viterbi chose first, the rest in table order (by cost), then the reading in
   hiragana and katakana. */
static void mz_cands(dime_ctx *ctx, dime_u8 n, dime_u8 first)
{
    const dime_tab *ct = convtab(ctx);
    dime_u8 pre, j, cnt, k[8];
    dime_char32 kv[DIME_RB_MAX];
    const dime_u8 *p, *q;
    ctx->ncand = 0;
    to_kata(kv, ctx->rbuf, n);
    mz_code(ctx, k, 0, n);
    p = mz_probe(ctx, k, n, &pre);
    if (p) {
        dime_u8 pass;
        for (pass = 0; pass < 2; pass++) {
            q = p + 2 + p[0]; cnt = q[-1];
            for (j = 0; j < cnt; j++) {
                if ((pass == 0) == (j == first)) {
                    if (q[3] == 0xFE) dime_cands_add(ctx, 0, 0, n, ctx->rbuf);
                    else if (q[3] == 0xFF) dime_cands_add(ctx, 0, 0, n, kv);
                    else {
                        dime_char32 v[DIME_CAND_LEN];
                        dime_u8 vn = dime_utf16_decode(q + 4, q[3], ct->big, v, DIME_CAND_LEN);
                        dime_cands_add(ctx, 0, 0, vn, v);
                    }
                }
                q += cand_size(q);
            }
        }
    }
    dime_cands_add(ctx, 0, 0, n, ctx->rbuf);
    dime_cands_add(ctx, 0, 0, n, kv);
    ctx->convlen = n;
    ctx->convc = 1;
    set_cllabel(ctx, ct);
    open_list(ctx, DIME_CL_CONVERT);
}

/* 讀音前 n 字的候選字：辭書的詞，後面附平假名、片假名
   Candidates for the first n kana: dictionary words, then hiragana and katakana. */
static void conv_cands(dime_ctx *ctx, const dime_tab *ct, dime_u8 n)
{
    dime_char32 kv[DIME_RB_MAX];
    if (ct->kind == DIME_TK_MOZC) { mz_cands(ctx, n, 0xFF); return; }
    reading_key(ctx, 0, n);
    tab_find(ctx, ct, TB.kbuf, (dime_u16)(2 * n));
    ctx->convlen = n;
    dime_cands_add(ctx, 0, 0, n, ctx->rbuf);
    to_kata(kv, ctx->rbuf, n);
    dime_cands_add(ctx, 0, 0, n, kv);
    ctx->convc = 1;
    set_cllabel(ctx, ct);
    open_list(ctx, DIME_CL_CONVERT);
}

/* Space：從讀音開頭轉換；功能詞直接送出，遇到要選字的段落就停下來列候選字。
   Space: convert from the start of the reading.  Function words are committed at once; the first piece
   that needs choosing stops here with its candidates. */
static void convert(dime_ctx *ctx, const dime_tab *ct)
{
    while (ctx->rbl) {
        dime_u8 kind, n, k;
        if (ct->kind == DIME_TK_MOZC) {
            if (!TB.mz_ready) break;
            n = mz_segment(ctx, &kind);
            if (kind != S_FUNC) { mz_cands(ctx, n, TB.mz_j); return; }
        } else {
            n = segment(ctx, ct, &kind);
            if (kind != S_FUNC) { conv_cands(ctx, ct, n); return; }
        }
        for (k = 0; k < n; k++) dime_enq(ctx, ctx->rbuf[k]);
        rb_drop(ctx, n);
    }
    close_list(ctx);
}

/* 目前段落用本頁第一個，後面各段都用第一個，全部送出 / take the first on this page, then the first for every later piece */
static void conv_all(dime_ctx *ctx)
{
    while (ctx->convc) tab_emit(ctx, (dime_u16)(ctx->cpage * ctx->page_size));
    ctx->cpage = 0;
}

/* 還沒查的字根：送出第一個候選，沒有就丟掉 / keys not looked up yet: emit the first match or drop them */
static void tab_pending(dime_ctx *ctx, const dime_tab *t)
{
    if (!ctx->tn) return;
    tab_lookup(ctx, t, ctx->tn);
    if (ctx->ncand) tab_emit(ctx, 0); else ctx->tn = 0;
}

/* ============================ 韓文兩套式 / Hangul ========================== */
/* 字母以相容字母編號表示（U+3131 + n）：子音 0–29，母音 30–50。
   hg_cho：子音 -> 初聲編號（0xFF = 不能當初聲）；hg_jong：子音 -> 終聲編號（0 = 不能當終聲）；
   hg_jc、hg_cc：終聲、初聲編號 -> 字母；hg_vv、hg_cc2：兩個母音、兩個終聲子音合成一個 {前, 後, 合成}。
   Jamo are numbered as compatibility jamo, U+3131 + n: consonants 0-29, vowels 30-50.
   hg_cho: consonant to initial number, 0xFF = cannot be one; hg_jong: consonant to final number,
   0 = cannot be one; hg_jc and hg_cc: final and initial numbers back to jamo; hg_vv and hg_cc2:
   compound vowels and finals as {first, second, compound}. */
static DIME_ROM dime_u8 hg_cho[30] = { 0,1,0xFF,2,0xFF,0xFF,3,4,5,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
                                       6,7,8,0xFF,9,10,11,12,13,14,15,16,17,18 };
static DIME_ROM dime_u8 hg_jong[30] = { 1,2,3,4,5,6,7,0,8,9,10,11,12,13,14,15,16,17,0,18,19,20,21,22,0,
                                        23,24,25,26,27 };
static DIME_ROM dime_u8 hg_jc[28] = { 0,0,1,2,3,4,5,6,8,9,10,11,12,13,14,15,16,17,19,20,21,22,23,25,26,
                                      27,28,29 };
static DIME_ROM dime_u8 hg_cc[19] = { 0,1,3,6,7,8,16,17,18,20,21,22,23,24,25,26,27,28,29 };
static DIME_ROM dime_u8 hg_vv[7][3] = { {38,30,39}, {38,31,40}, {38,50,41}, {43,34,44}, {43,35,45},
                                        {43,50,46}, {48,50,49} };
static DIME_ROM dime_u8 hg_cc2[11][3] = { {0,20,2}, {3,23,4}, {3,29,5}, {8,0,9}, {8,16,10}, {8,17,11},
                                          {8,20,12}, {8,27,13}, {8,28,14}, {8,29,15}, {17,20,19} };

/* 合成表查 a + b，沒有是 0xFF / look up a + b in a compound table, 0xFF = none */
static dime_u8 hg_pair(const dime_u8 (*tb)[3], dime_u8 n, dime_u8 a, dime_u8 b)
{
    dime_u8 k;
    for (k = 0; k < n; k++) if (tb[k][0] == a && tb[k][1] == b) return tb[k][2];
    return 0xFF;
}

/* 前端送得出這個字嗎 / can the frontend deliver c? */
static dime_bool can_out(dime_ctx *ctx, dime_char32 c)
{
    return !ctx->env->can_output || ctx->env->can_output(ctx->env->user, c);
}

/* 目前組字的文字，回傳字數；送不出整個音節就拆成字母
   Text of the pending syllable and its length; spelled as jamo if the syllable cannot be delivered */
static dime_u8 hg_text(dime_ctx *ctx, dime_char32 *o)
{
    dime_u8 n = 0;
    if (ctx->hg_l != 0xFF && ctx->hg_v != 0xFF) {
        dime_u16 r = (dime_u16)(((dime_u16)ctx->hg_l * 21 + (ctx->hg_v - 30)) * 28 + ctx->hg_t);
        dime_char32 s = 0xAC00u + r;        /* u16 運算：避開 32 位元乘法 / no 32-bit multiply */
        if (can_out(ctx, s)) { o[0] = s; return 1; }
        o[n++] = 0x3131u + hg_cc[ctx->hg_l];          /* 拆成字母 / spell it out */
        o[n++] = 0x3131u + ctx->hg_v;
        if (ctx->hg_t) o[n++] = 0x3131u + hg_jc[ctx->hg_t];
        return n;
    }
    if (ctx->hg_l != 0xFF) o[n++] = 0x3131u + hg_cc[ctx->hg_l];
    if (ctx->hg_v != 0xFF) o[n++] = 0x3131u + ctx->hg_v;
    return n;
}

/* 清空、送出、是否組字中 / clear, commit, anything pending? */
static void hg_clear(dime_ctx *ctx)
{
    ctx->hg_l = ctx->hg_v = 0xFF; ctx->hg_t = 0; ctx->hg_hn = 0;
}

static void hg_commit(dime_ctx *ctx)
{
    dime_char32 o[3];
    dime_u8 n = hg_text(ctx, o), k;
    for (k = 0; k < n; k++) dime_enq(ctx, o[k]);
    hg_clear(ctx);
}

static int hg_busy(const dime_ctx *ctx) { return ctx->hg_l != 0xFF || ctx->hg_v != 0xFF; }

/* 用第 k 個漢字取代組字中的音節 / replace the pending syllable with hanja k */
static void hg_pick(dime_ctx *ctx, dime_u16 k)
{
    dime_u8 j;
    for (j = 0; j < ctx->cands[k].vlen; j++) dime_enq(ctx, ctx->cands[k].v[j]);
    hg_clear(ctx);
    close_list(ctx);
}

/* 韓文事件。母音前的子音是初聲；母音後的子音先當終聲，再來一個母音時移到下一個字當初聲。
   Hangul events.  A consonant before a vowel is an initial.  One after a vowel is taken as a final, and
   moves on to begin the next syllable if another vowel follows. */
static dime_u16 hg_feed(dime_ctx *ctx, dime_u8 type, dime_char32 c)
{
    dime_u8 j, x;
    if (type == DIME_EV_KEY && c == DIME_KEY_BACKSPACE && hg_busy(ctx)) {   /* 回到上一個狀態 / back to the previous state */
        if (ctx->hg_hn) {
            ctx->hg_hn--;
            ctx->hg_l = ctx->hg_hist[ctx->hg_hn][0];
            ctx->hg_v = ctx->hg_hist[ctx->hg_hn][1];
            ctx->hg_t = ctx->hg_hist[ctx->hg_hn][2];
        }
        else if (ctx->hg_t) ctx->hg_t = 0;
        else if (ctx->hg_v != 0xFF && ctx->hg_l != 0xFF) ctx->hg_v = 0xFF;
        else ctx->hg_l = ctx->hg_v = 0xFF;
        return DIME_R_CONSUMED;
    }
    if (ctx->clkind != DIME_CL_NONE) {      /* 漢字候選 / hanja candidates */
        if (type != DIME_EV_KEY) return DIME_R_CONSUMED;
        switch ((dime_u8)c) {
        case DIME_KEY_ENTER: hg_pick(ctx, (dime_u16)(ctx->cpage * ctx->page_size)); break;
        case DIME_KEY_ESC:   close_list(ctx); break;
        case DIME_KEY_SPACE: case DIME_KEY_PGDN: case DIME_KEY_DOWN:
            ctx->cpage++;
            if (ctx->cpage * ctx->page_size >= ctx->ncand) ctx->cpage = 0;
            break;
        case DIME_KEY_PGUP: case DIME_KEY_UP:
            if (ctx->cpage) ctx->cpage--;
            break;
        }
        return DIME_R_CONSUMED;
    }
    if (type == DIME_EV_KEY && c == DIME_KEY_CONVERT && hg_busy(ctx)) {     /* 漢字轉換 / hanja conversion */
        dime_char32 o[3];
        dime_u8 n = hg_text(ctx, o);
        const dime_tab *ct = convtab(ctx);
        if (ct && ct->kind == DIME_TK_TABLE && n == 1) {
            dime_memset(TB.kbuf, 0, DIME_MAXKEY);
            TB.kbuf[0] = (dime_u8)(o[0] >> 8); TB.kbuf[1] = (dime_u8)o[0];
            tab_find(ctx, ct, TB.kbuf, 2);
            if (ctx->ncand) {
                ctx->convc = 1; ctx->convlen = 0;
                set_cllabel(ctx, ct);
                open_list(ctx, DIME_CL_HANJA);
            }
        }
        return DIME_R_CONSUMED;
    }
    if (type == DIME_EV_KEY && c == DIME_KEY_ESC && hg_busy(ctx)) { hg_clear(ctx); return DIME_R_CONSUMED; }
    if (type != DIME_EV_SYMBOL || c < 0x3131 || c > 0x3163) {   /* 其他鍵：先送出 / commit first */
        if (hg_busy(ctx)) hg_commit(ctx);
        return 0;
    }
    j = (dime_u8)(c - 0x3131);
    if (ctx->hg_hn == 8) {                  /* 記下目前狀態給 Backspace，滿了丟最舊的 / save the state for Backspace, dropping the oldest */
        dime_memcpy(ctx->hg_hist[0], ctx->hg_hist[1], 21);
        ctx->hg_hn = 7;
    }
    ctx->hg_hist[ctx->hg_hn][0] = ctx->hg_l;
    ctx->hg_hist[ctx->hg_hn][1] = ctx->hg_v;
    ctx->hg_hist[ctx->hg_hn][2] = ctx->hg_t;
    ctx->hg_hn++;
    if (j >= 30) {                          /* 母音 / vowel */
        if (ctx->hg_v == 0xFF) { ctx->hg_v = j; return DIME_R_CONSUMED; }
        if (!ctx->hg_t) {
            x = hg_pair(hg_vv, 7, ctx->hg_v, j);
            if (x != 0xFF) { ctx->hg_v = x; return DIME_R_CONSUMED; }
            hg_commit(ctx); ctx->hg_v = j; return DIME_R_CONSUMED;
        }
        {   /* 終聲移到下一個字 / the final moves to the next syllable */
            dime_u8 cc = hg_jc[ctx->hg_t], k, keep = 0;
            for (k = 0; k < 11; k++)
                if (hg_cc2[k][2] == cc) { keep = hg_jong[hg_cc2[k][0]]; cc = hg_cc2[k][1]; break; }
            ctx->hg_t = keep;
            hg_commit(ctx);
            ctx->hg_l = hg_cho[cc]; ctx->hg_v = j;
        }
        return DIME_R_CONSUMED;
    }
    if (ctx->hg_v == 0xFF) {                /* 子音 / consonant */
        if (ctx->hg_l != 0xFF) hg_commit(ctx);
        ctx->hg_l = hg_cho[j];
        if (ctx->hg_l == 0xFF) { ctx->hg_hn = 0; dime_enq(ctx, 0x3131u + j); }
        return DIME_R_CONSUMED;
    }
    if (ctx->hg_l == 0xFF) { hg_commit(ctx); ctx->hg_l = hg_cho[j]; return DIME_R_CONSUMED; }
    if (!ctx->hg_t) {
        if (hg_jong[j]) { ctx->hg_t = hg_jong[j]; return DIME_R_CONSUMED; }
        hg_commit(ctx); ctx->hg_l = hg_cho[j]; return DIME_R_CONSUMED;
    }
    x = hg_pair(hg_cc2, 11, hg_jc[ctx->hg_t], j);
    if (x != 0xFF) { ctx->hg_t = hg_jong[x]; return DIME_R_CONSUMED; }
    hg_commit(ctx); ctx->hg_l = hg_cho[j];
    return DIME_R_CONSUMED;
}

/* ============================ 查表引擎的事件 / table engine events ========= */
/* c 是第幾個選字鍵，不是就 -1 / which selection key c is, or -1 */
static int sel_index(dime_ctx *ctx, const dime_tab *t, dime_u8 c)
{
    dime_u8 b[20], k;
    if (dime_read(ctx, t, 64, 20, b)) return -1;
    for (k = 0; k < t->nsel; k++)
        if (dime_rd16(b + 2 * k, t->big) == c) return k;
    return -1;
}

/* 其他鍵：先送出第一個候選與讀音，按鍵不用掉 / other keys commit first */
static dime_u16 tb_other(dime_ctx *ctx, const dime_tab *t)
{
    if (!ctx->tn && !ctx->rbl) return 0;
    tab_pending(ctx, t);
    rb_flush(ctx);
    return 0;
}

/* 查表引擎的事件，依序處理：轉換清單開著時直接打下一個假名、開著的清單、編輯鍵、字根鍵。
   Table engine events, in order: typing on while conversions are listed, an open list, editing keys, and
   radical keys. */
static dime_u16 tb_feed(dime_ctx *ctx, dime_u8 type, dime_char32 c)
{
    const dime_tab *t = curtab(ctx);
    dime_u8 al;
    dime_u16 k;

    if (ctx->clkind != DIME_CL_NONE && ctx->convc && type == DIME_EV_SYMBOL &&
        c > ' ' && c < 0x80 && is_key(ctx, t, (dime_u8)c)) {
        dime_u8 lc = (dime_u8)((c >= 'A' && c <= 'Z') ? c | 0x20 : c);
        if (sel_index(ctx, t, lc) < 0) conv_all(ctx);  /* 直接打下一個假名：先確定 / typing on accepts the conversion */
    }
    if (ctx->clkind != DIME_CL_NONE) {      /* 候選字清單 / candidate list */
        if (type != DIME_EV_KEY) return DIME_R_CONSUMED;
        switch ((dime_u8)c) {
        case DIME_KEY_ENTER:
            if (ctx->convc) conv_all(ctx); else tab_emit(ctx, (dime_u16)(ctx->cpage * ctx->page_size));
            return DIME_R_CONSUMED;
        case DIME_KEY_ESC:
            close_list(ctx);
            return DIME_R_CONSUMED;
        case DIME_KEY_LEFT: case DIME_KEY_RIGHT:
            if (ctx->convc) {               /* 縮短／加長這一段 / resize the segment */
                dime_u8 n = ctx->convlen;
                if (c == DIME_KEY_LEFT && n > 1) n--;
                if (c == DIME_KEY_RIGHT && n + 1 <= ctx->rbl && n + 1 <= DIME_MAXKEY / 2) n++;
                conv_cands(ctx, convtab(ctx), n);
                return DIME_R_CONSUMED;
            }
            break;
        }
        switch ((dime_u8)c) {
        case DIME_KEY_SPACE: case DIME_KEY_PGDN: case DIME_KEY_RIGHT: case DIME_KEY_DOWN:
            ctx->cpage++;
            if (ctx->cpage * ctx->page_size >= ctx->ncand) ctx->cpage = 0;
            break;
        case DIME_KEY_PGUP: case DIME_KEY_LEFT: case DIME_KEY_UP:
            if (ctx->cpage) ctx->cpage--;
            break;
        }
        return DIME_R_CONSUMED;
    }
    if (type == DIME_EV_KEY) {
        switch ((dime_u8)c) {
        case DIME_KEY_SPACE:                /* 查表／轉換 / look up or convert */
            if (convtab(ctx)) {
                tab_pending(ctx, t);
                if (!ctx->rbl) return DIME_R_CONSUMED;
                convert(ctx, convtab(ctx));
                return DIME_R_CONSUMED;
            }
            if (!ctx->tn) return 0;
            tab_lookup(ctx, t, ctx->tn);
            if (ctx->ncand == 1) tab_emit(ctx, 0);
            else if (ctx->ncand) { ctx->cllabel_len = 0; set_cllabel(ctx, t); open_list(ctx, DIME_CL_SELECT); }
            return DIME_R_CONSUMED;
        case DIME_KEY_ENTER:                /* 送出原始按鍵 / emit the raw keys */
            if (convtab(ctx) && ctx->rbl) { tab_pending(ctx, t); rb_flush(ctx); return DIME_R_CONSUMED; }
            if (!ctx->tn) return 0;
            for (k = 0; k < ctx->tn; k++) dime_enq(ctx, ctx->tkey[k]);
            ctx->tn = 0;
            return DIME_R_CONSUMED;
        case DIME_KEY_ESC:
            if (!ctx->tn && !ctx->rbl) return 0;
            ctx->tn = 0; ctx->rbl = 0;
            return DIME_R_CONSUMED;
        case DIME_KEY_BACKSPACE:
            if (ctx->tn) { ctx->tn--; return DIME_R_CONSUMED; }
            if (ctx->rbl) { ctx->rbl--; return DIME_R_CONSUMED; }
            return 0;
        }
        return tb_other(ctx, t);
    }
    if (type != DIME_EV_SYMBOL || c >= 0x80) return tb_other(ctx, t);
    al = (dime_u8)c;
    if (!(t->flags & DIME_TF_CASE) && al >= 'A' && al <= 'Z') al |= 0x20;
    if (!is_key(ctx, t, al)) return tb_other(ctx, t);
    if (t->flags & DIME_TF_AUTO) {
        /* 加上這個鍵就不再是任何鍵的開頭：先送出目前的字，再重新開始
           With this key added nothing in the table would match: commit the current one and start over */
        int flush = ctx->tn >= t->K;
        if (!flush) {
            dime_u8 key[DIME_MAXKEY];
            dime_u32 i;
            dime_memset(key, 0, sizeof key);
            dime_memcpy(key, ctx->tkey, ctx->tn);
            key[ctx->tn] = al;
            i = tab_lower(ctx, t, key);
            if (i < t->a) tab_entry(ctx, t, i);
            flush = i >= t->a || dime_memcmp(TB.ent, key, (dime_u16)(ctx->tn + 1));
        }
        if (flush && ctx->tn) {
            tab_lookup(ctx, t, ctx->tn);
            if (ctx->ncand) tab_emit(ctx, 0); else ctx->tn = 0;
        }
        ctx->tkey[ctx->tn++] = al;
        if (!tab_lookup(ctx, t, ctx->tn) && ctx->ncand == 1) tab_emit(ctx, 0);
        ctx->ncand = 0;
        return DIME_R_CONSUMED;
    }
    if (ctx->tn < t->K && ctx->tn < sizeof ctx->tkey) ctx->tkey[ctx->tn++] = al;
    return DIME_R_CONSUMED;
}

/* ============================ 介面 / interface ============================= */
dime_u16 dime_tb_feed(dime_ctx *ctx, dime_u8 type, dime_char32 c)
{
    ctx->status = DIME_ST_NONE;
    if (cureng(ctx)->kind == DIME_KIND_HANGUL) return hg_feed(ctx, type, c);
    return tb_feed(ctx, type, c);
}

dime_u16 dime_tb_select(dime_ctx *ctx, dime_u16 index)
{
    ctx->status = DIME_ST_NONE;
    if (index >= ctx->ncand) return DIME_R_CONSUMED;
    if (cureng(ctx)->kind == DIME_KIND_HANGUL) hg_pick(ctx, index);
    else tab_emit(ctx, index);
    return DIME_R_CONSUMED;
}

/* 離開（切換引擎、中英）：打到一半的與讀音都送出 / leaving: commit everything */
void dime_tb_commit(dime_ctx *ctx)
{
    if (cureng(ctx)->kind == DIME_KIND_HANGUL) {
        if (hg_busy(ctx)) hg_commit(ctx);
    } else {
        tab_pending(ctx, curtab(ctx));
        rb_flush(ctx);
        ctx->tn = 0;
    }
    close_list(ctx);
}

/* 丟掉打到一半的東西，不送出 / discard everything pending */
void dime_tb_reset(dime_ctx *ctx)
{
    ctx->tn = ctx->rbl = 0;
    hg_clear(ctx);
    close_list(ctx);
}

/* 切換到查表引擎，或暫存區搬動之後 / on switching to a table engine, or after the scratch area moved */
void dime_tb_enter(dime_ctx *ctx)
{
    dime_tb_reset(ctx);
    mz_load(ctx);
}

/* 組字區 = 韓文組字中的音節 + 讀音 + 打到一半的字根名稱
   Composition = the pending Hangul syllable + the reading + the names of keys typed so far */
void dime_tb_preedit(dime_ctx *ctx)
{
    dime_preedit *pe = &ctx->pe;
    dime_u16 n = 0;
    dime_u8 k;
    pe->text = ctx->petext;
    pe->nseg = 0;
    if (cureng(ctx)->kind == DIME_KIND_HANGUL) n = hg_text(ctx, ctx->petext);
    for (k = 0; k < ctx->rbl && n < DIME_PRE_MAX; k++) ctx->petext[n++] = ctx->rbuf[k];
    for (k = 0; k < ctx->tn && n + 2 <= DIME_PRE_MAX; k++)
        n += key_name(ctx, curtab(ctx), ctx->tkey[k], ctx->petext + n);
    pe->len = n;
    pe->caret = n;
    /* 段落：組字中的音節與讀音 = ACTIVE，打到一半的字根 = RAW
       Segments: syllable and reading are ACTIVE, unfinished keys are RAW */
    {
        dime_u16 act;
        dime_u16 keys = 0;
        for (k = 0; k < ctx->tn; k++) {
            dime_char32 tmp[2];
            keys += key_name(ctx, curtab(ctx), ctx->tkey[k], tmp);
        }
        if (keys > n) keys = n;
        act = (dime_u16)(n - keys);
        if (act) { pe->seg[pe->nseg].start = 0; pe->seg[pe->nseg].len = act;
                   pe->seg[pe->nseg++].kind = DIME_SEG_ACTIVE; }
        if (keys) { pe->seg[pe->nseg].start = act; pe->seg[pe->nseg].len = keys;
                    pe->seg[pe->nseg++].kind = DIME_SEG_RAW; }
    }
}

/* 名稱和選字鍵，從中繼資料區讀 / name and selection keys, read from the metadata block */
int dime_tb_info(const dime_ctx *ctx, const dime_eng *e, dime_engine_info *out)
{
    const dime_tab *t = &ctx->tabs[e->tab];
    dime_u8 b[20], k;
    dime_ctx *c = (dime_ctx *)ctx;          /* 只讀字表 / reads the table only */
    out->label_len = meta_label(c, t, 84, out->label);
    if (!dime_read(c, t, 64, 20, b)) {
        out->nsel = t->nsel > DIME_PAGE_MAX ? DIME_PAGE_MAX : t->nsel;
        for (k = 0; k < out->nsel; k++) out->selkeys[k] = dime_rd16(b + 2 * k, t->big);
    }
    return DIME_OK;
}

/* 掛上查表字表：一般表格／韓文 -> 新引擎；轉換表（假名轉漢字、韓文漢字、Mozc）
   -> 掛在最近一個查表或韓文引擎上。
   Attach a lookup table: a plain or Hangul table becomes a new engine; a converter (kana-kanji, hanja,
   Mozc) joins the most recent table or Hangul engine. */
int dime_tb_attach(dime_ctx *ctx, dime_u8 tab)
{
    dime_tab *t = &ctx->tabs[tab];
    dime_eng *e;
    int k;
    if (dime_scratch_need(ctx, t->kind == DIME_TK_MOZC ? sizeof(dime_tb_scratch) : DIME_TB_BASE) < 0)
        return DIME_E_NOMEM;
    if (t->kind == DIME_TK_MOZC || (t->flags & DIME_TF_CONV)) {
        for (k = ctx->neng - 1; k >= 0; k--)
            if (ctx->eng[k].kind == DIME_KIND_TABLE || ctx->eng[k].kind == DIME_KIND_HANGUL) {
                ctx->eng[k].aux = tab;
                ctx->eng[k].flags |= DIME_EF_CONVERT;
                if (k == ctx->cureng) mz_load(ctx);
                return k;
            }
        return DIME_E_NOTARGET;
    }
    if (ctx->neng >= DIME_MAX_ENG) return DIME_E_FULL;
    e = &ctx->eng[ctx->neng];
    e->kind = (t->flags & DIME_TF_HANGUL) ? DIME_KIND_HANGUL : DIME_KIND_TABLE;
    e->flags = (dime_u8)(t->flags & (DIME_EF_AUTO | DIME_EF_CASE));
    e->tab = tab;
    e->aux = 0xFF;
    if (ctx->neng == 0) {
        ctx->cureng = 0;
        ctx->neng = 1;
        dime_tb_enter(ctx);
        return 0;
    }
    return ctx->neng++;
}
