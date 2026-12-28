/* SPDX-License-Identifier: (Apache-2.0 OR BSD-2-Clause-Patent) AND MIT */
/* ==========================================================================
 * dime_phrase.c - 注音詞庫引擎 / Bopomofo phrase engine
 *
 * 由 DOSIME 2.3 移植（行為相同，用 tests/ 的差異測試比對）。
 * 讀音 -> 格子（lattice）-> Viterbi 找分數總和最大的切法 -> UTF-32 文字；
 * 使用者選字、學習表、自訂詞（加詞）、聯想詞。
 * Ported from DOSIME 2.3 with identical behaviour (checked by the differential test in
 * tests/).  Readings fill a lattice, a Viterbi walk finds the cut with the highest total
 * score, and that gives the UTF-32 text.  Also here: user choices, the learned-word table,
 * added phrases and associated phrases.
 *
 * 一個按鍵的流程 / what a key does:
 *   符號 -> set_comp（累積聲介韻 collect the parts）-> 聲調 tone -> finish_syllable
 *        -> insert_phone -> build（填格子 fill the lattice）-> walk（選詞 choose words）
 *
 * 演算法來自小麥注音（McBopomofo）的 Gramambular2，MIT 授權：
 *   Copyright (c) 2011-2026 Mengjuei Hsieh et al.
 *   Permission is hereby granted, free of charge, to any person obtaining a
 *   copy of this software ... (全文見 / full text in third_party/MIT-McBopomofo.txt)
 * The lattice walk follows McBopomofo's Gramambular2 (MIT, see above).
 *
 * 【字表 / table】docs/TABLES.md 的種類 1：
 *   phone = 聲母<<9 | 介音<<7 | 韻母<<3 | 聲調（每欄 0 = 沒有；聲調 0 = 一聲）
 *   index[phone] = u32 群組位移, u16 群組大小, u16 筆數
 *   record = u8 音節數, u8 UTF-16 單位數, i16 分數, u16 後續音節[n-1], u16 值[]
 * Kind 1 of docs/TABLES.md:
 *   phone = initial<<9 | medial<<7 | final<<3 | tone (0 = none; tone 0 = first tone)
 *   index[phone] = u32 group offset, u16 group size, u16 count
 *   record = u8 syllables, u8 UTF-16 units, i16 score, u16 other syllables[n-1], u16 value[]
 * ========================================================================== */
#include "dime_int.h"

#define PH  (*(dime_ph_scratch *)ctx->scr)     /* 注音引擎的暫存區 / this engine's scratch area */
#define VMAX (DIME_CAND_LEN + 1)        /* 解碼上限：多一個字用來判斷「太長」 / one extra character to detect "too long" */

/* ---- 注音符號 <-> 成分 / Bopomofo symbols <-> components ---- */
/* 回傳 type<<5 | index（1 聲母、2 介音、3 韻母、4 聲調），0 = 不是注音符號
   Returns type<<5 | index (1 initial, 2 medial, 3 final, 4 tone), or 0 if not Bopomofo. */
static dime_u8 sym_class(dime_char32 c)
{
    if (c >= 0x3105 && c <= 0x3119) return (dime_u8)(0x20 | (c - 0x3105 + 1));
    if (c >= 0x3127 && c <= 0x3129) return (dime_u8)(0x40 | (c - 0x3127 + 1));
    if (c >= 0x311A && c <= 0x3126) return (dime_u8)(0x60 | (c - 0x311A + 1));
    if (c == 0x02CA) return 0x81;       /* ˊ */
    if (c == 0x02C7) return 0x82;       /* ˇ */
    if (c == 0x02CB) return 0x83;       /* ˋ */
    if (c == 0x02D9) return 0x84;       /* ˙ */
    return 0;
}

/* sym_class 的反向，聲調除外 / the inverse of sym_class, tones excluded */
static dime_char32 comp_sym(dime_u8 type, dime_u8 idx)
{
    if (type == 1) return 0x3105 + idx - 1;
    if (type == 2) return 0x3127 + idx - 1;
    return 0x311A + idx - 1;
}

/* 目前引擎的詞庫 / the current engine's phrase table */
static const dime_tab *dict(const dime_ctx *ctx)
{
    return &ctx->tabs[ctx->eng[ctx->cureng].tab];
}

/* ============================ 群組掃描 / group scan ======================== */
/* 每筆記錄呼叫一次；rec 只在呼叫期間有效 / called for every record; rec is valid only during the call */
typedef void (*group_cb)(dime_ctx *ctx, const dime_u8 *rec, dime_u32 off);

/* 以 phone ph 開頭的所有詞，每筆呼叫 cb（rec 在 chunk 內，off = 字表位移）。
   群組每次讀 4 KB；記錄跨過結尾時從它開始重讀下一塊。
   Call cb for every word that begins with syllable ph (rec lies in chunk, off is its table offset).
   The group is read 4 KB at a time; a record cut by the end starts the next read. */
static void gscan(dime_ctx *ctx, dime_u16 ph, group_cb cb)
{
    const dime_tab *t = dict(ctx);
    dime_u8  ent[8];
    dime_u32 pos, left;
    dime_u16 got, o, sz;

    if (dime_read(ctx, t, t->a + ((dime_u32)ph << 3), 8, ent)) return;
    pos  = dime_rd32(ent, t->big) + t->b;
    left = dime_rd16(ent + 4, t->big);
    while (left) {
        got = left > DIME_CHUNK ? DIME_CHUNK : (dime_u16)left;
        if (dime_read(ctx, t, pos, got, PH.chunk)) return;
        for (o = 0; o + 4 <= got; o += sz) {
            const dime_u8 *r = PH.chunk + o;
            if (!r[0]) return;                  /* 字表損壞 / damaged table */
            sz = (dime_u16)(4 + 2 * (r[0] - 1) + 2 * r[1]);
            if (o + sz > got) break;
            cb(ctx, r, pos + o);
        }
        if (!o) break;
        pos += o; left -= o;
    }
}

/* 記錄能不能放在位置 b_i：長度 <= 8、不超出組字區、後續音節都相符。回傳長度或 0。
   Does the record fit at b_i: at most 8 syllables, inside the buffer, all later syllables equal?
   Returns its length, or 0. */
static dime_u16 rec_match(dime_ctx *ctx, const dime_u8 *r)
{
    dime_u16 n = r[0], k;
    dime_u8 big = dict(ctx)->big;
    if (n > DIME_MAX_SPAN || PH.b_i + n > ctx->nsyl) return 0;
    for (k = 1; k < n; k++)
        if (dime_rd16(r + 4 + 2 * (k - 1), big) != ctx->phones[PH.b_i + k]) return 0;
    return n;
}

/* 記錄的值解碼成 UTF-32（最多 VMAX 字），回傳字數 / decode a record's value */
static dime_u8 rec_val(dime_ctx *ctx, const dime_u8 *r, dime_char32 *v)
{
    return dime_utf16_decode(r + 4 + 2 * (r[0] - 1), r[1], dict(ctx)->big, v, VMAX);
}

/* 從 b_i 起、長 l 的使用者選字，沒有就是 0 / the user choice at b_i spanning l, or 0 */
static dime_ovr *find_ovr(dime_ctx *ctx, dime_u16 l)
{
    dime_u16 k;
    for (k = 0; k < DIME_NOVR; k++)
        if (ctx->ovrs[k].i != 0xFF && ctx->ovrs[k].i == PH.b_i && ctx->ovrs[k].l == l)
            return &ctx->ovrs[k];
    return 0;
}

/* ============================ 學習 / learning ============================== */
/* 長詞與學過的片段一致嗎？學習表每一筆（長度 <= 這個詞）在詞內每個位移 k 比對讀音；
   讀音相同的片段就必須是同樣的字。units = 值的 UTF-16 單位數。
   Does a longer word agree with what was learned?  Every learned entry no longer than this word is
   tried at each offset k inside it; where the readings match, the characters must match too.  units
   is the UTF-16 length of the value. */
static int rec_consistent(dime_ctx *ctx, dime_u8 units, const dime_char32 *val, dime_u16 n)
{
    dime_u16 e, k, j;
    for (e = 0; e < ctx->nusr; e++) {
        const dime_usr *u = &ctx->usr[e];
        if (u->len > n) continue;
        for (k = 0; k + u->len <= n; k++) {
            for (j = 0; j < u->len && u->phones[j] == ctx->phones[PH.b_i + k + j]; j++)
                ;
            if (j < u->len) continue;
            if (units != n) return 0;                    /* 不是一音一字 / not 1:1 */
            if (u->vlen == u->len && !dime_c32eq(val + k, u->v, u->vlen)) return 0;
        }
    }
    return 1;
}

/* 兩筆是否完全相同（讀音、文字、種類）/ same reading, text and type? */
static int usr_same(const dime_usr *a, const dime_usr *b)
{
    dime_u8 k;
    if (a->len != b->len || a->vlen != b->vlen || a->type != b->type) return 0;
    for (k = 0; k < a->len; k++) if (a->phones[k] != b->phones[k]) return 0;
    return dime_c32eq(a->v, b->v, a->vlen);
}

/* u 放到學習表最前面（最近使用）：一模一樣的先拿掉；表滿就丟最舊的。
   Put u at the front, as most recently used: an identical entry is removed first, and a full table
   loses its oldest. */
static void usr_insert(dime_ctx *ctx, const dime_usr *u)
{
    dime_u16 b, k;
    for (b = 0; b < ctx->nusr; b++)
        if (usr_same(&ctx->usr[b], u)) break;
    if (b < ctx->nusr) {
        for (k = b; k + 1 < ctx->nusr; k++) ctx->usr[k] = ctx->usr[k + 1];
        ctx->nusr--;
    } else if (ctx->nusr >= DIME_USR_MAX) {
        ctx->nusr--;
    }
    for (k = ctx->nusr; k; k--) ctx->usr[k] = ctx->usr[k - 1];
    ctx->usr[0] = *u;
    ctx->nusr++;
    ctx->udirty = 1;
}

/* 送出時把使用者選過的詞記進學習表（type 0）。沒動過的詞不學。
   On commit, learn the words the user chose (type 0).  Words left as they were are not learned. */
static void learn_ovrs(dime_ctx *ctx)
{
    dime_u16 k;
    dime_usr u;
    for (k = 0; k < DIME_NOVR; k++) {
        const dime_ovr *o = &ctx->ovrs[k];
        if (o->i == 0xFF) continue;
        dime_memset(&u, 0, sizeof u);
        u.len = o->l;
        u.vlen = o->vlen;
        dime_memcpy(u.phones, &ctx->phones[o->i], (dime_u16)(2 * o->l));
        dime_memcpy(u.v, o->v, (dime_u16)(sizeof(dime_char32) * o->vlen));
        usr_insert(ctx, &u);
    }
}

/* 學習表套用到從 b_i 開始的格子：自訂詞（type 1）建立或接管這一格、分數 0；
   學過的詞（type 0）只改已存在格子的值；有使用者選字或已套用的格子不動。
   Apply the user table to the slots starting at b_i.  An added phrase (type 1) creates or takes over
   its slot with score 0; a learned word (type 0) only changes the value of a slot that already has a
   word.  Slots holding a user choice, or already set from the table, are left alone.  The table is
   ordered by recency, so the most recent entry wins. */
static void usr_apply(dime_ctx *ctx)
{
    dime_u16 e, k;
    for (e = 0; e < ctx->nusr; e++) {
        const dime_usr *u = &ctx->usr[e];
        dime_node *nd;
        if (PH.b_i + u->len > ctx->nsyl) continue;
        for (k = 0; k < u->len && u->phones[k] == ctx->phones[PH.b_i + k]; k++)
            ;
        if (k < u->len) continue;
        nd = &PH.nodes[PH.b_i][u->len - 1];
        if (nd->flags & (DIME_NF_OVR | DIME_NF_USR)) continue;
        if (u->type == 1) nd->score = 0;
        else if (!(nd->flags & DIME_NF_WORD)) continue;
        nd->val   = e;
        nd->vlen  = u->vlen;
        nd->flags |= DIME_NF_WORD | DIME_NF_USR | DIME_NF_AGREE;
    }
}

/* ============================ 組字引擎 / engine ============================ */
/* 擴充字庫（tools/extphrase.py）加進來的單字不一定送得出去。它們的分數都在表頭記的門檻以下，
 * 只查這些字，原字庫沒有額外的負擔。
 * Characters added to an extended table may not be deliverable.  They all score below the
 * threshold in the header; only those are checked, so a plain table costs nothing. */
static int sendable(dime_ctx *ctx, const dime_u8 *r, const dime_char32 *v)
{
    const dime_tab *t = dict(ctx);
    if (!t->xscore || !ctx->env->can_output || (dime_i16)dime_rd16(r + 2, t->big) >= t->xscore) return 1;
    return ctx->env->can_output(ctx->env->user, v[0]);
}

/* 第一個詞（分數最高）決定這格的分數；使用者選字固定 OVRSCORE；第一個詞和學過的
   片段不一致時，後面第一個一致的詞取代「值」但不改分數。
   Fill one lattice slot.  The first word has the highest score and sets the slot's score; a user
   choice always scores OVRSCORE.  If the first word contradicts what was learned, the first later one
   that agrees replaces the value but not the score, so the cut into words stays the same. */
static void cb_build(dime_ctx *ctx, const dime_u8 *r, dime_u32 off)
{
    dime_u16 n = rec_match(ctx, r);
    dime_node *nd;
    dime_ovr *o;
    dime_char32 v[VMAX];
    dime_u8 vc;
    dime_u32 voff;
    if (!n) return;
    nd = &PH.nodes[PH.b_i][n - 1];
    if (nd->flags & DIME_NF_OVR) return;
    vc = rec_val(ctx, r, v);
    voff = off + 4 + 2 * (n - 1);
    o = find_ovr(ctx, n);
    if (o && o->vlen == vc && dime_c32eq(o->v, v, vc)) {
        nd->score = DIME_OVRSCORE; nd->val = voff; nd->vlen = r[1];
        nd->flags = DIME_NF_WORD | DIME_NF_OVR;
        return;
    }
    if (nd->flags & DIME_NF_AGREE) return;
    if (!(nd->flags & DIME_NF_WORD)) {
        if (!sendable(ctx, r, v)) return;
        nd->score = (dime_i16)dime_rd16(r + 2, dict(ctx)->big);
        nd->val = voff; nd->vlen = r[1]; nd->flags = DIME_NF_WORD;
        if (rec_consistent(ctx, r[1], v, n)) nd->flags |= DIME_NF_AGREE;
    } else if (rec_consistent(ctx, r[1], v, n) && sendable(ctx, r, v)) {
        nd->val = voff; nd->vlen = r[1]; nd->flags |= DIME_NF_AGREE;
    }
}

/* 重填整個格子：每個起點先掃詞庫，再套用學習表 / refill the lattice: scan the table at each start, then apply the user table */
static void build(dime_ctx *ctx)
{
    dime_memset(PH.nodes, 0, sizeof PH.nodes);
    for (PH.b_i = 0; PH.b_i < ctx->nsyl; PH.b_i++) {
        gscan(ctx, ctx->phones[PH.b_i], cb_build);
        usr_apply(ctx);
    }
}

/* 格子一格的值放進 out（最多 DIME_CAND_LEN 字，也不超過 out）/ node value -> out */
static void node_text(dime_ctx *ctx, const dime_node *nd)
{
    dime_u8 n, room = (dime_u8)(DIME_OUT_MAX - ctx->outlen);
    if (room > DIME_CAND_LEN) room = DIME_CAND_LEN;
    if (nd->flags & DIME_NF_USR) {
        const dime_usr *u = &ctx->usr[(dime_u16)nd->val];
        n = u->vlen < room ? u->vlen : room;
        dime_memcpy(ctx->out + ctx->outlen, u->v, (dime_u16)(sizeof(dime_char32) * n));
    } else {
        dime_u8 raw[4 * DIME_CAND_LEN];
        dime_u16 units = nd->vlen > 2 * DIME_CAND_LEN ? 2 * DIME_CAND_LEN : nd->vlen;
        if (dime_read(ctx, dict(ctx), nd->val, (dime_u16)(2 * units), raw)) units = 0;
        n = dime_utf16_decode(raw, units, dict(ctx)->big, ctx->out + ctx->outlen, room);
    }
    ctx->outlen += n;
}

/* Viterbi：vscore[j] = 讀完前 j 個音節的最佳總分；某位置連單字都沒有時，以
   -32000 接一個「？」佔位（長度 0）。回溯後把每段的值放進 out，填 syloff 與 words。
   Viterbi: vscore[j] is the best total after j syllables.  Where not even a single character exists,
   a full-width question mark stands in for -32000 (length 0).  Walking back then puts each piece's
   text in out and fills syloff and words. */
static void walk(dime_ctx *ctx)
{
    dime_u16 i, l, j, n, c;
    dime_u8  segs[2 * DIME_MAX_SYL];
    for (i = 0; i <= DIME_MAX_SYL; i++) PH.vscore[i] = DIME_NONE32;
    PH.vscore[0] = 0;
    for (i = 0; i < ctx->nsyl; i++) {
        dime_i32 base = PH.vscore[i];
        if (base == DIME_NONE32) continue;
        for (l = 1; l <= DIME_MAX_SPAN; l++) {
            const dime_node *nd = &PH.nodes[i][l - 1];
            if ((nd->flags & DIME_NF_WORD) && i + l <= ctx->nsyl) {
                dime_i32 s = base + nd->score;
                if (s > PH.vscore[i + l]) {
                    PH.vscore[i + l] = s; PH.vfrom[i + l] = (dime_u8)i; PH.vlen[i + l] = (dime_u8)l;
                }
            }
        }
        if (!(PH.nodes[i][0].flags & DIME_NF_WORD)) {
            dime_i32 s = base - 32000;
            if (s > PH.vscore[i + 1]) {
                PH.vscore[i + 1] = s; PH.vfrom[i + 1] = (dime_u8)i; PH.vlen[i + 1] = 0;
            }
        }
    }
    n = 0;                              /* 由後往前記下 (起點, 長度)，下面倒著取 / pairs from the end, taken in reverse */
    for (j = ctx->nsyl; j; j = PH.vfrom[j]) { segs[n++] = PH.vfrom[j]; segs[n++] = PH.vlen[j]; }
    ctx->outlen = 0;
    ctx->nword = 0;
    while (n) {
        dime_u16 len = segs[n - 1], from = segs[n - 2];
        dime_word *w = &ctx->words[ctx->nword++];
        n -= 2;
        ctx->syloff[from] = (dime_u8)ctx->outlen;
        w->from = (dime_u8)from; w->len = (dime_u8)len;
        w->start = (dime_u8)ctx->outlen; w->fixed = 0;
        if (!len) {
            if (ctx->outlen < DIME_OUT_MAX) ctx->out[ctx->outlen++] = DIME_U_QMARK;
        } else {
            const dime_node *nd = &PH.nodes[from][len - 1];
            for (c = 0; c < len; c++) ctx->syloff[from + c] = (dime_u8)(ctx->outlen + c);
            node_text(ctx, nd);
            w->fixed = (nd->flags & DIME_NF_OVR) ? 1 : 0;
        }
        w->n = (dime_u8)(ctx->outlen - w->start);
    }
    ctx->syloff[ctx->nsyl] = (dime_u8)ctx->outlen;
}

static void rebuild(dime_ctx *ctx) { build(ctx); walk(ctx); }

/* ============================ 組字區編輯 / buffer editing ================== */
/* 清掉還沒成為音節的注音 / drop the syllable being typed */
static void clear_partial(dime_ctx *ctx)
{
    ctx->p_comp[0] = ctx->p_comp[1] = ctx->p_comp[2] = 0;
    ctx->p_n = 0;
}

/* 清空組字區、選字清單和使用者選字；聯想詞清單不動 / empty the buffer, selection list and user choices; an association list stays */
static void clear_all(dime_ctx *ctx)
{
    clear_partial(ctx);
    ctx->nsyl = ctx->cursor = ctx->outlen = 0;
    ctx->syloff[0] = 0;
    ctx->nword = 0;
    if (ctx->clkind == DIME_CL_SELECT) ctx->clkind = DIME_CL_NONE;
    dime_memset(ctx->ovrs, 0xFF, sizeof ctx->ovrs);
}

/* 送出：學習、記下最後一個字（聯想用）、out 放進 commit 佇列、清空。
   Commit: learn, remember the last character for associations, queue out, and clear. */
static void commit(dime_ctx *ctx)
{
    dime_u16 k;
    learn_ovrs(ctx);
    ctx->lastch = ctx->outlen ? ctx->out[ctx->outlen - 1] : 0;
    for (k = 0; k < ctx->outlen; k++) dime_enq(ctx, ctx->out[k]);
    clear_all(ctx);
}

/* 在游標插入音節 ph（滿了先送出）；游標後的選字右移，跨過游標的失效。
   Insert syllable ph at the cursor, committing first if the buffer is full.  User choices after the
   cursor move right; those spanning it are void. */
static void insert_phone(dime_ctx *ctx, dime_u16 ph)
{
    dime_u16 k;
    if (ctx->nsyl >= DIME_MAX_SYL) commit(ctx);
    for (k = ctx->nsyl; k > ctx->cursor; k--) ctx->phones[k] = ctx->phones[k - 1];
    ctx->phones[ctx->cursor] = ph;
    ctx->nsyl++;
    for (k = 0; k < DIME_NOVR; k++) {
        dime_ovr *o = &ctx->ovrs[k];
        if (o->i == 0xFF) continue;
        if (o->i >= ctx->cursor) o->i++;
        else if (o->i + o->l > ctx->cursor) o->i = 0xFF;
    }
    ctx->cursor++;
    rebuild(ctx);
}

/* 刪掉游標前的音節；使用者選字比照處理 / delete the syllable before the cursor, adjusting user choices likewise */
static void delete_before(dime_ctx *ctx)
{
    dime_u16 d = ctx->cursor - 1, k;
    for (k = 0; k < DIME_NOVR; k++) {
        dime_ovr *o = &ctx->ovrs[k];
        if (o->i == 0xFF) continue;
        if (o->i > d) o->i--;
        else if (o->i + o->l > d) o->i = 0xFF;
    }
    for (k = d + 1; k < ctx->nsyl; k++) ctx->phones[k - 1] = ctx->phones[k];
    ctx->nsyl--; ctx->cursor--;
    rebuild(ctx);
}

/* 設定（或取代）一個注音成分；同種類再按一次就取代，並移到輸入順序最後。
   p_stk 記輸入順序，Backspace 依它刪。
   Set or replace one part of the syllable; typing the same kind again replaces it and moves it to the
   end of the typing order.  p_stk holds that order for Backspace. */
static void set_comp(dime_ctx *ctx, dime_u8 type, dime_u8 idx)
{
    dime_u8 s, d = 0;
    if (type == 1) ctx->bpmf_ikey = 0;
    ctx->p_comp[type - 1] = idx;
    for (s = 0; s < ctx->p_n; s++)
        if (ctx->p_stk[s] != type) ctx->p_stk[d++] = ctx->p_stk[s];
    ctx->p_stk[d++] = type;
    ctx->p_n = d;
}

/* 聲調決定後組成音節碼，插入組字區 / with the tone known, build the syllable code and insert it */
static void finish_syllable(dime_ctx *ctx, dime_u8 tone)
{
    dime_u16 ph = (dime_u16)(((((dime_u16)ctx->p_comp[0] << 2 | ctx->p_comp[1]) << 4
                               | ctx->p_comp[2]) << 3) | tone);
    clear_partial(ctx);
    insert_phone(ctx, ph);
}

/* ============================ 注音鍵盤排列 / Bopomofo layouts ================== */
/* 大千：ASCII -> 符號 / standard layout */
static const char bpmf_dc_keys[] = "1qaz2wsxedcrfv5tgbyhnujm8ik,9ol.0p;/-6347";
static const dime_u16 bpmf_dc_syms[] = {
    0x3105,0x3106,0x3107,0x3108,0x3109,0x310A,0x310B,0x310C,0x310D,0x310E,0x310F,
    0x3110,0x3111,0x3112,0x3113,0x3114,0x3115,0x3116,0x3117,0x3118,0x3119,
    0x3127,0x3128,0x3129,
    0x311A,0x311B,0x311C,0x311D,0x311E,0x311F,0x3120,0x3121,0x3122,0x3123,0x3124,0x3125,0x3126,
    0x02CA,0x02C7,0x02CB,0x02D9 };

/* 26 鍵排列：每個字母 4 格
   [0] 音節空的時候 / when the syllable is empty
   [1] 音節已有同類或之後的成分時（0 = 同 [0]）/ when that part or a later one is already there (0 = same as [0])
   [2] 結束時只剩這個聲母，改成這個韻母（0 = 不改）/ the final it becomes if it ends up alone (0 = unchanged)
   [3] 接ㄧㄩ時改用的聲母（ㄐㄑㄒ）/ the palatal initial to use before ㄧ or ㄩ
   26-key layouts: four entries for each letter, with the meanings above. */
static const dime_u16 bpmf_et26[26][4] = {
    {0x311A,0,0,0},           {0x3105,0,0,0},           {0x3115,0,0,0x3112},      /* a ㄚ  b ㄅ  c ㄕ/ㄒ */
    {0x3109,0x02D9,0,0},      {0x3127,0,0,0},           {0x3108,0x02CA,0,0},      /* d ㄉ˙ e ㄧ  f ㄈˊ */
    {0x3113,0,0,0x3110},      {0x310F,0x3126,0x3126,0}, {0x311E,0,0,0},           /* g ㄓ/ㄐ h ㄏㄦ i ㄞ */
    {0x3116,0x02C7,0,0},      {0x310E,0x02CB,0,0},      {0x310C,0x3125,0x3125,0}, /* j ㄖˇ k ㄎˋ l ㄌㄥ */
    {0x3107,0x3122,0x3122,0}, {0x310B,0x3123,0x3123,0}, {0x311B,0,0,0},           /* m ㄇㄢ n ㄋㄣ o ㄛ */
    {0x3106,0x3121,0x3121,0}, {0x3117,0x311F,0,0},      {0x311C,0,0,0},           /* p ㄆㄡ q ㄗㄟ r ㄜ */
    {0x3119,0,0,0},           {0x310A,0x3124,0x3124,0}, {0x3129,0,0,0},           /* s ㄙ  t ㄊㄤ u ㄩ */
    {0x310D,0,0,0x3111},      {0x3118,0x311D,0,0},      {0x3128,0,0,0},           /* v ㄍ/ㄑ w ㄘㄝ x ㄨ */
    {0x3114,0,0,0},           {0x3120,0,0,0} };                                   /* y ㄔ  z ㄠ */
static const dime_u16 bpmf_hsu[26][4] = {
    {0x3118,0x311F,0,0},      {0x3105,0,0,0},           {0x3115,0,0,0x3112},      /* a ㄘㄟ b ㄅ c ㄕ/ㄒ */
    {0x3109,0x02CA,0,0},      {0x3127,0x311D,0,0},      {0x3108,0x02C7,0,0},      /* d ㄉˊ e ㄧㄝ f ㄈˇ */
    {0x310D,0x311C,0x311C,0}, {0x310F,0x311B,0x311B,0}, {0x311E,0,0,0},           /* g ㄍㄜ h ㄏㄛ i ㄞ */
    {0x3113,0x02CB,0,0x3110}, {0x310E,0x3124,0x3124,0}, {0x310C,0x3125,0x3126,0}, /* j ㄓ/ㄐˋ k ㄎㄤ l ㄌㄥㄦ */
    {0x3107,0x3122,0x3122,0}, {0x310B,0x3123,0x3123,0}, {0x3121,0,0,0},           /* m ㄇㄢ n ㄋㄣ o ㄡ */
    {0x3106,0,0,0},           {0,0,0,0},                {0x3116,0,0,0},           /* p ㄆ  q －  r ㄖ */
    {0x3119,0x02D9,0,0},      {0x310A,0,0,0},           {0x3129,0,0,0},           /* s ㄙ˙ t ㄊ  u ㄩ */
    {0x3114,0,0,0x3111},      {0x3120,0,0,0},           {0x3128,0,0,0},           /* v ㄔ/ㄑ w ㄠ x ㄨ */
    {0x311A,0,0,0},           {0x3117,0,0,0} };                                   /* y ㄚ  z ㄗ */

/* 按鍵（1–26）在目前排列的那一列，沒有就是 0 / the row for a key (1-26) in the current layout, or 0 */
static const dime_u16 *bpmf_row(const dime_ctx *ctx, dime_u8 key)
{
    if (key < 1 || key > 26) return 0;
    return ctx->bpmf_lay == DIME_BPMF_ETEN26 ? bpmf_et26[key - 1] : bpmf_hsu[key - 1];
}

/* ㄐㄑㄒ 與 ㄓㄔㄕ（ㄍ）依介音決定 / palatal or not, from the medial */
static void bpmf_fix(dime_ctx *ctx)
{
    const dime_u16 *r = bpmf_row(ctx, ctx->bpmf_ikey);
    if (!r || !r[3] || !ctx->p_comp[0]) return;
    ctx->p_comp[0] = (dime_u8)(sym_class(ctx->p_comp[1] == 1 || ctx->p_comp[1] == 3 ? r[3] : r[0]) & 0x1F);
}

/* 結束音節前：只剩不能單獨成音的聲母就換成同鍵的韻母
   Before the syllable ends: a lone initial that cannot be a syllable becomes the final on the same key */
static void bpmf_lone(dime_ctx *ctx)
{
    const dime_u16 *r = bpmf_row(ctx, ctx->bpmf_ikey);
    if (!r || !r[2] || !ctx->p_comp[0] || ctx->p_comp[1] || ctx->p_comp[2]) return;
    clear_partial(ctx);
    set_comp(ctx, 3, (dime_u8)(sym_class(r[2]) & 0x1F));
}

/* DIME_EV_BPMFKEY：把按鍵換成符號類別（sym_class）；回傳 0 = 不是注音鍵。
   key = 字母序號 1–26，大千排列是 0。busy = 這個鍵的第一種意思已經用不上了。
   Translate a key into the symbol class to apply; 0 if it is not a Bopomofo key.  *key receives the
   letter number 1-26, or 0 in the standard layout.  busy means that the key's first meaning no longer
   fits the pending syllable. */
static dime_u8 bpmf_key(dime_ctx *ctx, dime_char32 c, dime_u8 *key)
{
    const dime_u16 *r;
    dime_u8 cls, t, k, busy = 0;
    *key = 0;
    if (c >= 'A' && c <= 'Z') c |= 0x20;
    if (ctx->bpmf_lay == DIME_BPMF_DACHEN) {
        for (k = 0; bpmf_dc_keys[k]; k++)
            if ((dime_char32)(dime_u8)bpmf_dc_keys[k] == c) return sym_class(bpmf_dc_syms[k]);
        return 0;
    }
    if (c < 'a' || c > 'z') return 0;
    *key = (dime_u8)(c - 'a' + 1);
    r = bpmf_row(ctx, *key);
    if (!r[0]) return 0;
    t = (dime_u8)(sym_class(r[0]) >> 5);           /* [0] 的種類 / type of the empty-syllable meaning */
    for (k = (dime_u8)(t - 1); k < 3; k++) if (ctx->p_comp[k]) busy = 1;
    if (t == 1 && ctx->p_n) busy = 1;
    cls = sym_class(busy && r[1] ? r[1] : r[0]);
    return cls;
}

/* ============================ 候選字 / candidates ========================== */
/* 收進涵蓋游標音節 b_p 的詞 / collect words that cover syllable b_p, the one at the cursor */
static void cb_cand(dime_ctx *ctx, const dime_u8 *r, dime_u32 off)
{
    dime_u16 n = rec_match(ctx, r);
    dime_char32 v[VMAX];
    dime_u8 vc;
    (void)off;
    if (!n || PH.b_i + n <= PH.b_p) return;
    vc = rec_val(ctx, r, v);
    if (vc > DIME_CAND_LEN) return;
    if (!sendable(ctx, r, v)) return;
    dime_cands_add(ctx, (dime_u8)PH.b_i, (dime_u8)n, vc, v);
}

/* 同上，來源是學習表 / the same, from the user table */
static void usr_cands(dime_ctx *ctx)
{
    dime_u16 e, k;
    for (e = 0; e < ctx->nusr; e++) {
        const dime_usr *u = &ctx->usr[e];
        if (PH.b_i + u->len > ctx->nsyl || PH.b_i + u->len <= PH.b_p) continue;
        for (k = 0; k < u->len && u->phones[k] == ctx->phones[PH.b_i + k]; k++)
            ;
        if (k == u->len) dime_cands_add(ctx, (dime_u8)PH.b_i, u->len, u->vlen, u->v);
    }
}

/* 開啟候選字清單：起點 b_p-7 .. b_p，先學習表、再詞庫，穩定排序讓長詞在前。
   游標在最後面時，選的是它前面的音節。
   Open the candidate list.  Words may start at b_p-7 .. b_p; the user table comes first, then the
   phrase table, and a stable insertion sort puts longer words in front.  With the cursor at the end,
   the syllable before it is the one chosen. */
static void open_cands(dime_ctx *ctx)
{
    dime_u16 start, k, j;
    ctx->ncand = 0;
    PH.b_p = ctx->cursor < ctx->nsyl ? ctx->cursor : ctx->cursor - 1;
    start = PH.b_p >= DIME_MAX_SPAN - 1 ? PH.b_p - (DIME_MAX_SPAN - 1) : 0;
    for (PH.b_i = start; PH.b_i <= PH.b_p; PH.b_i++) usr_cands(ctx);
    for (PH.b_i = start; PH.b_i <= PH.b_p; PH.b_i++) gscan(ctx, ctx->phones[PH.b_i], cb_cand);
    for (k = 1; k < ctx->ncand; k++)
        for (j = k; j && ctx->cands[j].l > ctx->cands[j - 1].l; j--) {
            dime_cand t = ctx->cands[j];
            ctx->cands[j] = ctx->cands[j - 1];
            ctx->cands[j - 1] = t;
        }
    if (ctx->ncand) { ctx->clkind = DIME_CL_SELECT; ctx->cpage = 0; }
}

/* 第 b 個候選字變成使用者選字（重疊的舊選字失效；表滿就用第一格）。
   Candidate b becomes a user choice.  Older choices that overlap it are void; when no slot is free
   the first is reused. */
static void select_cand(dime_ctx *ctx, dime_u16 b)
{
    const dime_cand *c = &ctx->cands[b];
    dime_u16 lo = c->i, hi = c->i + c->l, k;
    dime_ovr *slot = 0;
    for (k = 0; k < DIME_NOVR; k++) {
        dime_ovr *o = &ctx->ovrs[k];
        if (o->i != 0xFF) {
            if (o->i >= hi || lo >= (dime_u16)(o->i + o->l)) continue;
            o->i = 0xFF;
        }
        if (!slot) slot = o;
    }
    if (!slot) slot = &ctx->ovrs[0];
    slot->i = c->i; slot->l = c->l; slot->vlen = c->vlen;
    dime_memcpy(slot->v, c->v, sizeof slot->v);
    rebuild(ctx);
}

/* 下一頁會繞回第一頁，上一頁不繞 / next wraps to the first page, previous does not */
static void page_next(dime_ctx *ctx)
{
    ctx->cpage++;
    if (ctx->cpage * ctx->page_size >= ctx->ncand) ctx->cpage = 0;
}

static void page_prev(dime_ctx *ctx)
{
    if (ctx->cpage) ctx->cpage--;
}

/* 選字清單開著時：所有事件都用掉（同 DOSIME）。/ list open: everything is consumed */
static void cand_event(dime_ctx *ctx, dime_u8 type, dime_char32 c)
{
    if (type != DIME_EV_KEY) return;
    switch ((dime_u8)c) {
    case DIME_KEY_ENTER: {
        dime_u16 b = ctx->cpage * ctx->page_size;
        if (b < ctx->ncand) { select_cand(ctx, b); ctx->clkind = DIME_CL_NONE; }
        break;
    }
    case DIME_KEY_ESC:   ctx->clkind = DIME_CL_NONE; break;
    case DIME_KEY_SPACE: case DIME_KEY_PGDN: case DIME_KEY_RIGHT: case DIME_KEY_DOWN:
        page_next(ctx); break;
    case DIME_KEY_PGUP:  case DIME_KEY_LEFT: case DIME_KEY_UP:
        page_prev(ctx); break;
    }
}

/* ============================ 自訂詞 / added phrases ======================= */
/* 游標前 n 個字加成自訂詞（每個音節剛好一個字才做）。
   Add the n characters before the cursor as a phrase, provided each syllable gave one character. */
static void add_phrase(dime_ctx *ctx, dime_u16 n)
{
    dime_u16 from, so, len;
    dime_usr u;
    if (ctx->cursor < n) return;
    from = ctx->cursor - n;
    so   = ctx->syloff[from];
    len  = ctx->syloff[ctx->cursor] - so;
    if (len != n) return;
    dime_memset(&u, 0, sizeof u);
    u.len = (dime_u8)n; u.vlen = (dime_u8)len; u.type = 1;
    dime_memcpy(u.phones, &ctx->phones[from], (dime_u16)(2 * n));
    dime_memcpy(u.v, ctx->out + so, (dime_u16)(sizeof(dime_char32) * len));
    dime_memcpy(ctx->msg, ctx->out + so, (dime_u16)(sizeof(dime_char32) * len));
    ctx->msglen = (dime_u8)len;
    ctx->status = DIME_ST_PHRASE_ADDED;
    usr_insert(ctx, &u);
    rebuild(ctx);
}

/* ============================ 聯想詞 / associated phrases ================== */
/* 以 lastch 二分搜尋聯想表索引，整筆記錄（<= 128 位元組）解碼進候選字清單。
   Binary-search the association index for lastch and decode its record, at most 128 bytes, into the
   candidate list. */
static void asc_load(dime_ctx *ctx)
{
    const dime_eng *e = &ctx->eng[ctx->cureng];
    const dime_tab *t;
    dime_u8  rec[128 + 2], ent[8];
    dime_u32 lo, hi, mid, off = 0, room;
    dime_u16 k, p, len;
    int found = 0;

    if (ctx->clkind == DIME_CL_ASSOC) ctx->clkind = DIME_CL_NONE;
    if (e->aux == 0xFF || !ctx->lastch) return;
    t = &ctx->tabs[e->aux];
    lo = 0; hi = t->b;
    while (lo < hi) {
        dime_u32 cp;
        mid = (lo + hi) >> 1;
        if (dime_read(ctx, t, t->a + (mid << 3), 8, ent)) return;
        cp = dime_rd32(ent, t->big);
        if (cp == ctx->lastch) { off = dime_rd32(ent + 4, t->big); found = 1; break; }
        if (cp < ctx->lastch) lo = mid + 1; else hi = mid;
    }
    if (!found) return;
    room = t->d > off ? t->d - off : 0;          /* 不讀過檔尾 / stay inside the table */
    len = room > 128 ? 128 : (dime_u16)room;
    if (!len || dime_read(ctx, t, t->c + off, len, rec)) return;
    ctx->ncand = 0;
    for (k = 0, p = 1; k < rec[0] && p < len; k++) {
        dime_char32 v[DIME_CAND_LEN];
        dime_u8 units = rec[p], n;
        if (p + 1 + 2 * units > len) break;
        n = dime_utf16_decode(rec + p + 1, units, t->big, v, DIME_CAND_LEN);
        if (ctx->ncand < DIME_MAX_CAND) {
            dime_cand *c = &ctx->cands[ctx->ncand++];
            c->i = c->l = 0; c->vlen = n;
            dime_memcpy(c->v, v, (dime_u16)(sizeof(dime_char32) * n));
        }
        p = (dime_u16)(p + 1 + 2 * units);
    }
    if (ctx->ncand) { ctx->clkind = DIME_CL_ASSOC; ctx->cpage = 0; }
}

/* 選了第 b 個聯想詞：送出並以它的最後一個字連鎖查下一批。
   Association b was picked: commit it, then look up the next batch from its last character. */
static void asc_pick(dime_ctx *ctx, dime_u16 b)
{
    const dime_cand *c = &ctx->cands[b];
    dime_u16 k;
    for (k = 0; k < c->vlen; k++) dime_enq(ctx, c->v[k]);
    ctx->lastch = c->vlen ? c->v[c->vlen - 1] : 0;
    asc_load(ctx);
}

/* 【聯想】顯示中：翻頁、Esc 用掉；其他事件關閉清單後照常處理（回傳 0）。
   While associations are shown, paging and Esc are consumed; anything else closes the list and is
   then handled as usual (returns 0). */
static int asc_event(dime_ctx *ctx, dime_u8 type, dime_char32 c)
{
    if (type == DIME_EV_KEY) {
        if (c == DIME_KEY_PGDN) { page_next(ctx); return 1; }
        if (c == DIME_KEY_PGUP) { page_prev(ctx); return 1; }
    }
    ctx->clkind = DIME_CL_NONE;
    return type == DIME_EV_KEY && c == DIME_KEY_ESC;
}

/* ============================ 事件 / events ================================ */
/* 與輸入法無關的按鍵：有組字（或輸入中的注音）就先送出，按鍵本身不用掉。
   nav = 導覽／功能鍵：還沒有任何音節時不碰輸入中的注音（同 DOSIME 的延伸鍵）。
   A key of no interest here: commit whatever is pending and leave the key unconsumed.  nav marks
   navigation and function keys, which do not disturb the syllable being typed while the buffer is
   empty, as DOSIME treats extended keys. */
static dime_u16 other_key(dime_ctx *ctx, int nav)
{
    if (nav && !ctx->nsyl) return 0;
    if (!ctx->p_n && !ctx->nsyl) return 0;
    commit(ctx);
    return 0;
}

/* 事件的入口；開著的清單先處理 / entry point for events; an open list comes first */
dime_u16 dime_ph_feed(dime_ctx *ctx, dime_u8 type, dime_char32 c)
{
    dime_u8 cls;

    ctx->status = DIME_ST_NONE;
    if (ctx->clkind == DIME_CL_SELECT) { cand_event(ctx, type, c); return DIME_R_CONSUMED; }
    if (ctx->clkind == DIME_CL_ASSOC && asc_event(ctx, type, c)) return DIME_R_CONSUMED;

    switch (type) {
    case DIME_EV_LITERAL:                   /* 全形標點等 / punctuation */
        commit(ctx);
        dime_enq(ctx, c);
        return DIME_R_CONSUMED;
    case DIME_EV_OTHER:
        return other_key(ctx, c == DIME_OTHER_NAV);
    case DIME_EV_SYMBOL:
        cls = sym_class(c);
        if (!cls) return other_key(ctx, 0);
        if ((cls >> 5) == 4) {              /* 聲調 / tone */
            if (!ctx->p_n) return other_key(ctx, 0);
            finish_syllable(ctx, (dime_u8)(cls & 0x1F));
            return DIME_R_CONSUMED;
        }
        set_comp(ctx, (dime_u8)(cls >> 5), (dime_u8)(cls & 0x1F));
        return DIME_R_CONSUMED;
    case DIME_EV_BPMFKEY: {
        dime_u8 key;
        cls = bpmf_key(ctx, c, &key);
        if (!cls) return other_key(ctx, 0);
        if ((cls >> 5) == 4) {
            if (!ctx->p_n) return other_key(ctx, 0);
            bpmf_fix(ctx);
            bpmf_lone(ctx);
            finish_syllable(ctx, (dime_u8)(cls & 0x1F));
            return DIME_R_CONSUMED;
        }
        set_comp(ctx, (dime_u8)(cls >> 5), (dime_u8)(cls & 0x1F));
        if ((cls >> 5) == 1 && key) ctx->bpmf_ikey = key;
        bpmf_fix(ctx);
        return DIME_R_CONSUMED;
    }
    case DIME_EV_KEY:
        break;
    default:
        return 0;
    }

    if (c >= DIME_KEY_ADD_PHRASE_2 && c <= DIME_KEY_ADD_PHRASE_2 + 6) {
        if (!ctx->nsyl) return other_key(ctx, 0);
        add_phrase(ctx, (dime_u16)(c - DIME_KEY_ADD_PHRASE_2 + 2));
        return DIME_R_CONSUMED;
    }
    switch ((dime_u8)c) {
    case DIME_KEY_ENTER:                    /* 送出並聯想 / commit, then associations */
        if (!ctx->p_n && !ctx->nsyl) return 0;
        commit(ctx);
        asc_load(ctx);
        return DIME_R_CONSUMED;
    case DIME_KEY_ESC:
        if (ctx->p_n) { clear_partial(ctx); return DIME_R_CONSUMED; }
        if (!ctx->nsyl) return 0;
        clear_all(ctx);
        return DIME_R_CONSUMED;
    case DIME_KEY_BACKSPACE:
        if (ctx->p_n) {
            ctx->p_n--;
            ctx->p_comp[ctx->p_stk[ctx->p_n] - 1] = 0;
            bpmf_fix(ctx);
            return DIME_R_CONSUMED;
        }
        if (ctx->cursor) { delete_before(ctx); return DIME_R_CONSUMED; }
        return ctx->nsyl ? DIME_R_CONSUMED : 0;
    case DIME_KEY_SPACE:
        if (ctx->p_n) {                                                     /* 一聲 / first tone */
            bpmf_fix(ctx); bpmf_lone(ctx);
            finish_syllable(ctx, 0);
            return DIME_R_CONSUMED;
        }
        if (!ctx->nsyl) return 0;
        open_cands(ctx);
        return DIME_R_CONSUMED;
    }
    /* 導覽鍵 / navigation keys */
    if (!ctx->nsyl) return 0;
    switch ((dime_u8)c) {
    case DIME_KEY_LEFT:  if (ctx->cursor) ctx->cursor--; return DIME_R_CONSUMED;
    case DIME_KEY_RIGHT: if (ctx->cursor < ctx->nsyl) ctx->cursor++; return DIME_R_CONSUMED;
    case DIME_KEY_HOME:  ctx->cursor = 0; return DIME_R_CONSUMED;
    case DIME_KEY_END:   ctx->cursor = ctx->nsyl; return DIME_R_CONSUMED;
    case DIME_KEY_DOWN:  open_cands(ctx); return DIME_R_CONSUMED;
    }
    return other_key(ctx, 1);
}

/* 前端選了第 index 個候選字 / the frontend picked candidate index */
dime_u16 dime_ph_select(dime_ctx *ctx, dime_u16 index)
{
    ctx->status = DIME_ST_NONE;
    if (index >= ctx->ncand) return DIME_R_CONSUMED;
    if (ctx->clkind == DIME_CL_SELECT) {
        select_cand(ctx, index);
        ctx->clkind = DIME_CL_NONE;
    } else if (ctx->clkind == DIME_CL_ASSOC) {
        asc_pick(ctx, index);
    }
    return DIME_R_CONSUMED;
}

void dime_ph_commit(dime_ctx *ctx)
{
    commit(ctx);
    ctx->clkind = DIME_CL_NONE;
}

void dime_ph_reset(dime_ctx *ctx)
{
    clear_all(ctx);
    ctx->clkind = DIME_CL_NONE;
}

dime_bool dime_ph_busy(const dime_ctx *ctx)
{
    return ctx->p_n || ctx->nsyl;
}

/* ============================ preedit ====================================== */
/* 加一個段落，空的略過 / append a segment, skipping empty ones */
static void add_seg(dime_preedit *pe, dime_u16 start, dime_u16 len, dime_u8 kind)
{
    if (!len || pe->nseg >= DIME_MAX_SEG) return;
    pe->seg[pe->nseg].start = start;
    pe->seg[pe->nseg].len = len;
    pe->seg[pe->nseg].kind = kind;
    pe->nseg++;
}

/* 文字 = out[0..at) + 輸入中的注音 + out[at..)，at = 游標音節的字位移。
   段落 = walk 的每個詞；輸入中的注音插在 at，跨過 at 的詞拆成兩段。
   Text = out[0..at) + the syllable being typed + out[at..), where at is the character offset of the
   cursor's syllable.  Segments are the words of the walk; the typed part goes in at `at`, and a word
   spanning it is split in two. */
void dime_ph_preedit(dime_ctx *ctx)
{
    dime_preedit *pe = &ctx->pe;
    dime_u16 at = ctx->syloff[ctx->cursor], k, raw = 0;
    dime_u8 w, inserted;

    pe->text = ctx->petext;
    pe->nseg = 0;
    for (k = 0; k < at; k++) ctx->petext[k] = ctx->out[k];
    for (k = 0; k < 3; k++)
        if (ctx->p_comp[k]) ctx->petext[at + raw++] = comp_sym((dime_u8)(k + 1), ctx->p_comp[k]);
    for (k = at; k < ctx->outlen; k++) ctx->petext[k + raw] = ctx->out[k];
    pe->len = (dime_u16)(ctx->outlen + raw);
    pe->caret = (dime_u16)(at + raw);
    inserted = raw == 0;

    for (w = 0; w < ctx->nword; w++) {
        const dime_word *wd = &ctx->words[w];
        dime_u16 s = wd->start, e = (dime_u16)(wd->start + wd->n);
        dime_u8 kind = (dime_u8)(DIME_SEG_WORD | (wd->fixed ? DIME_SEG_FIXED : 0));
        if (!inserted && s >= at) { add_seg(pe, at, raw, DIME_SEG_RAW); inserted = 1; }
        if (raw && s < at && at < e) {      /* 跨過游標的詞拆成兩段 / split a word that spans the cursor */
            add_seg(pe, s, (dime_u16)(at - s), kind);
            add_seg(pe, at, raw, DIME_SEG_RAW);
            inserted = 1;
            add_seg(pe, (dime_u16)(at + raw), (dime_u16)(e - at), kind);
            continue;
        }
        add_seg(pe, (dime_u16)(s >= at ? s + raw : s), (dime_u16)(e - s), kind);
    }
    if (!inserted) add_seg(pe, at, raw, DIME_SEG_RAW);
}

/* ============================ 掛上詞庫 / attach ============================ */
/* 建立注音引擎；一個 ctx 只能有一個。先確定記憶體夠再配置，失敗時不留下半套狀態。
   Create the phrase engine; a context holds only one.  Memory is checked before anything is
   allocated, so a failure leaves nothing half done. */
int dime_ph_attach_dict(dime_ctx *ctx, dime_u8 tab)
{
    dime_eng *e;
    dime_u8 k;
    void *usr;
    int r;
    for (k = 0; k < ctx->neng; k++)
        if (ctx->eng[k].kind == DIME_KIND_PHRASE) return DIME_E_CONFLICT;
    if (ctx->neng >= DIME_MAX_ENG) return DIME_E_FULL;
    /* 學習表（持久）與暫存區都要放得下 / room for the user table and the scratch */
    if (ctx->arena_used + DIME_ALIGN4(sizeof(dime_usr) * DIME_USR_MAX) +
        (sizeof(dime_ph_scratch) > ctx->scr_need ? sizeof(dime_ph_scratch) : ctx->scr_need)
        > ctx->arena_size) return DIME_E_NOMEM;
    r = dime_arena_alloc(ctx, sizeof(dime_usr) * DIME_USR_MAX, &usr);
    if (r < 0) return r;
    ctx->usr = (dime_usr *)usr;
    r = dime_scratch_need(ctx, sizeof(dime_ph_scratch));
    if (r < 0) return r;
    if (ctx->neng && ctx->eng[ctx->cureng].kind != DIME_KIND_PHRASE)
        dime_tb_enter(ctx);                 /* 暫存區搬了位置 / the scratch moved */
    e = &ctx->eng[ctx->neng];
    e->kind = DIME_KIND_PHRASE;
    e->flags = 0;
    e->tab = tab;
    e->aux = 0xFF;
    if (ctx->neng == 0) {
        ctx->cureng = 0;
        clear_all(ctx);
    }
    return ctx->neng++;
}
