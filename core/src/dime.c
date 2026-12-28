/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dime.c - DIME 公開 API：ctx、字表、引擎切換、commit 佇列、候選字、學習表
 *          public API: context, tables, engines, commit queue, candidates,
 *          user dictionary.  Engine logic lives in dime_<engine>.c.
 * ========================================================================== */
#include "dime_int.h"

#define CTX_MAGIC 0x454D4944UL          /* 'DIME' */

/* ============================ 共同小工具 / shared helpers ================== */
/* 一個字排進 commit 佇列 / queue one committed character */
void dime_enq(dime_ctx *ctx, dime_char32 c)
{
    if (ctx->qn < DIME_COMMIT_MAX) ctx->q[ctx->qn++] = c;   /* 滿了就丟掉 / drop */
}

/* 加一個候選字。i、l = 涵蓋的音節（查表引擎用 0）；同位置同文字的重複項、太長的和放不下的都略過。
   Add a candidate.  i and l are the syllables it covers (0 for table engines).  Duplicates of the
   same span and text, entries that are too long, and those beyond the list's end are skipped. */
void dime_cands_add(dime_ctx *ctx, dime_u8 i, dime_u8 l, dime_u8 n, const dime_char32 *v)
{
    dime_u16 k;
    dime_cand *c;
    if (n > DIME_CAND_LEN) return;
    for (k = 0; k < ctx->ncand; k++) {
        c = &ctx->cands[k];
        if (c->i == i && c->l == l && c->vlen == n && dime_c32eq(c->v, v, n)) return;
    }
    if (ctx->ncand >= DIME_MAX_CAND) return;
    c = &ctx->cands[ctx->ncand++];
    c->i = i; c->l = l; c->vlen = n;
    dime_memset(c->v, 0, sizeof c->v);
    dime_memcpy(c->v, v, (dime_u16)(sizeof(dime_char32) * n));
}

static int have_engine(const dime_ctx *ctx) { return ctx->neng != 0; }

/* 依目前引擎重建 ctx->pe / rebuild ctx->pe for the current engine */
static void refresh(dime_ctx *ctx)
{
    if (!have_engine(ctx)) return;
    switch (ctx->eng[ctx->cureng].kind) {
    case DIME_KIND_PHRASE: dime_ph_preedit(ctx); break;
    default:               dime_tb_preedit(ctx); break;
    }
}

/* 引擎函式的回傳值加上「什麼變了」的旗標（保守地設：用掉或送出就要求重畫）。
   Add the "what changed" flags to an engine's result.  Conservative: anything consumed or
   committed asks for a full redraw. */
static dime_u16 finish(dime_ctx *ctx, dime_u16 r)
{
    refresh(ctx);
    if (ctx->qn) r |= DIME_R_COMMIT;
    if (r) r |= DIME_R_PREEDIT | DIME_R_CANDS | DIME_R_STATUS;
    return r;
}

/* ============================ 初始化 / setup =============================== */
/* 最壞情況：學習表 + 最大的暫存區（Mozc 或注音）
   Worst case: the user dictionary plus the largest scratch area (Mozc or phrase engine). */
dime_u32 dime_ctx_size(void)
{
    dime_u32 scr = sizeof(dime_ph_scratch) > sizeof(dime_tb_scratch)
                 ? sizeof(dime_ph_scratch) : sizeof(dime_tb_scratch);
    return DIME_ALIGN4(sizeof(struct dime_ctx)) + DIME_ALIGN4(sizeof(dime_usr) * DIME_USR_MAX) + scr;
}

/* ctx、持久配置、暫存區加起來，從 ctx 開頭算 / context, persistent part and scratch, from the start of ctx */
dime_u32 dime_mem_used(const dime_ctx *ctx)
{
    return (dime_u32)(ctx->arena - (const dime_u8 *)ctx) + ctx->arena_used + ctx->scr_need;
}

/* 從 arena 配置一塊持久記憶體（不會釋放）。暫存區接在它後面，所以位置會往後移，原內容作廢；
   呼叫端要負責重新載入暫存區的東西。
   Allocate persistent memory from the arena; it is never freed.  The scratch area follows it, so it
   moves and its contents are lost: the caller must reload whatever was there. */
int dime_arena_alloc(dime_ctx *ctx, dime_u32 size, void **out)
{
    size = DIME_ALIGN4(size);
    if (ctx->arena_used + size + ctx->scr_need > ctx->arena_size) return DIME_E_NOMEM;
    *out = ctx->arena + ctx->arena_used;
    ctx->arena_used += size;
    ctx->scr = ctx->arena + ctx->arena_used;
    return DIME_OK;
}

/* 登記一個引擎要的暫存區大小，取最大值 / register an engine's scratch size; the largest wins */
int dime_scratch_need(dime_ctx *ctx, dime_u32 need)
{
    if (need <= ctx->scr_need) return DIME_OK;
    if (ctx->arena_used + need > ctx->arena_size) return DIME_E_NOMEM;
    ctx->scr_need = (dime_u16)need;
    return DIME_OK;
}

/* 整個 ctx 清成 0，再設少數不是 0 的初值；ctx 之後的記憶體是 arena。
   Clear the whole context, then set the few fields that do not start at 0.  The memory after it
   becomes the arena. */
dime_ctx *dime_init(void *mem, dime_u32 size, const dime_env *env)
{
    dime_ctx *ctx = (dime_ctx *)mem;
    dime_u32 n, head = DIME_ALIGN4(sizeof(struct dime_ctx));
    dime_u8 *p = (dime_u8 *)mem;
    if (!mem || !env || !env->read || size < head) return 0;
    for (n = 0; n < head; n++) p[n] = 0;
    ctx->arena = p + head;
    ctx->scr = ctx->arena;
    ctx->arena_size = size - head;
    ctx->env = env;
    ctx->magic = CTX_MAGIC;
    ctx->page_size = DIME_PAGE_MAX;
    ctx->pe.text = ctx->petext;
    ctx->hg_l = ctx->hg_v = 0xFF;
    dime_memset(ctx->ovrs, 0xFF, sizeof ctx->ovrs);
    return ctx;
}

/* 讀 64 位元組表頭，檢查後依 kind 掛上。失敗時 ntab 不變，掛到一半的那一格下次會重寫。
   Read and check the 64-byte header, then attach by kind.  On failure ntab is unchanged and the
   half-filled slot is simply overwritten next time. */
int dime_attach(dime_ctx *ctx, dime_u16 table)
{
    dime_u8 h[64], big, k;
    dime_tab *t;
    if (ctx->ntab >= DIME_MAX_TABLES) return DIME_E_FULL;
    t = &ctx->tabs[ctx->ntab];
    t->id = table;
    if (ctx->env->read(ctx->env->user, table, 0, 64, h)) return DIME_E_READ;
    if (dime_memcmp(h, "DIME", 4) || h[5] != 1 || h[6] > 1) return DIME_E_FORMAT;
    big = h[6];
    t->big = big;
    t->kind = h[4];
    t->a = dime_rd32(h + 16, big);
    t->b = dime_rd32(h + 20, big);
    t->c = dime_rd32(h + 24, big);
    t->d = dime_rd32(h + 28, big);
    switch (t->kind) {
    case DIME_TK_PHRASE: {
        int e;
        t->xscore = (dime_i16)dime_rd16(h + 38, big);
        e = dime_ph_attach_dict(ctx, ctx->ntab);
        if (e >= 0) { ctx->ntab++; refresh(ctx); }
        return e;
    }
    case DIME_TK_ASSOC:
        for (k = 0; k < ctx->neng; k++)
            if (ctx->eng[k].kind == DIME_KIND_PHRASE) {
                ctx->eng[k].aux = ctx->ntab;
                ctx->eng[k].flags |= DIME_EF_ASSOC;
                ctx->ntab++;
                return k;
            }
        return DIME_E_NOTARGET;
    case DIME_TK_TABLE:
    case DIME_TK_MOZC: {
        int e;
        if (t->kind == DIME_TK_TABLE) {
            t->K = h[32]; t->flags = h[33]; t->keytype = h[34];
            t->nsel = h[35] > DIME_PAGE_MAX ? DIME_PAGE_MAX : h[35];
            if (t->K > DIME_MAXKEY || t->K == 0) return DIME_E_FORMAT;
        } else {
            for (k = 0; k < 6; k++) t->p[k] = h[32 + k];
            t->flags = DIME_TF_CONV;
            if (!t->p[0] || t->p[0] > 64) return DIME_E_FORMAT;
            for (k = 1; k < 5; k++)             /* BOS、EOS、未知詞的類別 / class numbers */
                if (t->p[k] >= t->p[0]) return DIME_E_FORMAT;
        }
        ctx->ntab++;
        e = dime_tb_attach(ctx, (dime_u8)(ctx->ntab - 1));
        if (e < 0) { ctx->ntab--; return e; }
        refresh(ctx);
        return e;
    }
    }
    return DIME_E_FORMAT;
}

/* ============================ 引擎 / engines =============================== */
dime_u8 dime_engine_count(const dime_ctx *ctx) { return ctx->neng; }
dime_u8 dime_get_engine(const dime_ctx *ctx)   { return ctx->cureng; }

int dime_engine_info_get(const dime_ctx *ctx, dime_u8 engine, dime_engine_info *out)
{
    const dime_eng *e;
    if (engine >= ctx->neng) return DIME_E_RANGE;
    e = &ctx->eng[engine];
    dime_memset(out, 0, sizeof *out);
    out->kind = e->kind;
    out->flags = e->flags;
    if (e->kind == DIME_KIND_PHRASE) {       /* 「注音」，字表裡沒有名稱 / the table itself carries no name */
        out->label[0] = 0x6CE8; out->label[1] = 0x97F3;
        out->label_len = 2;
        return DIME_OK;
    }
    return dime_tb_info(ctx, e, out);
}

/* 先送出組字，再清掉暫存區給新引擎用；查表引擎另外載入 Mozc 的連接矩陣（dime_tb_enter）。
   Commit first, then clear the scratch area for the new engine.  Table engines also load the Mozc
   connection matrix (dime_tb_enter). */
dime_u16 dime_set_engine(dime_ctx *ctx, dime_u8 engine)
{
    dime_u16 r;
    if (engine >= ctx->neng) return 0;
    r = dime_commit(ctx);
    ctx->cureng = engine;
    ctx->clkind = DIME_CL_NONE;
    ctx->cllabel_len = 0;
    dime_memset(ctx->scr, 0, ctx->scr_need);
    if (ctx->eng[engine].kind != DIME_KIND_PHRASE) dime_tb_enter(ctx);
    return finish(ctx, (dime_u16)(r | DIME_R_CONSUMED));
}

/* ============================ 輸入 / input ================================= */
/* 只有注音引擎懂 BPMFKEY，其他引擎當成一般符號 / only the phrase engine knows BPMFKEY */
dime_u16 dime_feed(dime_ctx *ctx, dime_u8 type, dime_char32 c)
{
    dime_u16 r = 0;
    if (!have_engine(ctx)) return 0;
    switch (ctx->eng[ctx->cureng].kind) {
    case DIME_KIND_PHRASE: r = dime_ph_feed(ctx, type, c); break;
    default:               r = dime_tb_feed(ctx, type == DIME_EV_BPMFKEY ? DIME_EV_SYMBOL : type, c); break;
    }
    return finish(ctx, r);
}

dime_u8 dime_set_bpmf_layout(dime_ctx *ctx, dime_u8 layout)
{
    dime_u8 old = ctx->bpmf_lay;
    if (layout <= DIME_BPMF_HSU) { ctx->bpmf_lay = layout; ctx->bpmf_ikey = 0; }
    return old;
}

dime_u16 dime_select(dime_ctx *ctx, dime_u16 index)
{
    dime_u16 r = 0;
    if (!have_engine(ctx) || ctx->clkind == DIME_CL_NONE) return 0;
    switch (ctx->eng[ctx->cureng].kind) {
    case DIME_KIND_PHRASE: r = dime_ph_select(ctx, index); break;
    default:               r = dime_tb_select(ctx, index); break;
    }
    return finish(ctx, r);
}

dime_u16 dime_commit(dime_ctx *ctx)
{
    if (!have_engine(ctx)) return 0;
    ctx->status = DIME_ST_NONE;
    switch (ctx->eng[ctx->cureng].kind) {
    case DIME_KIND_PHRASE: dime_ph_commit(ctx); break;
    default:               dime_tb_commit(ctx); break;
    }
    return finish(ctx, 0);
}

void dime_reset(dime_ctx *ctx)
{
    if (!have_engine(ctx)) return;
    ctx->status = DIME_ST_NONE;
    switch (ctx->eng[ctx->cureng].kind) {
    case DIME_KIND_PHRASE: dime_ph_reset(ctx); break;
    default:               dime_tb_reset(ctx); break;
    }
    refresh(ctx);
}

/* 取走前 n 個，剩下的往前移 / take the first n and move the rest up */
dime_u16 dime_take_commit(dime_ctx *ctx, dime_char32 *dst, dime_u16 max)
{
    dime_u16 n = ctx->qn < max ? ctx->qn : max, k;
    for (k = 0; k < n; k++) dst[k] = ctx->q[k];
    for (k = n; k < ctx->qn; k++) ctx->q[k - n] = ctx->q[k];
    ctx->qn -= n;
    return n;
}

/* ============================ 查詢 / queries =============================== */
void dime_get_preedit(const dime_ctx *ctx, dime_preedit *out)
{
    *out = ctx->pe;
}

void dime_get_candidates(const dime_ctx *ctx, dime_cands *out)
{
    dime_u16 first = ctx->cpage * ctx->page_size;
    out->kind = ctx->clkind;
    out->total = ctx->clkind ? ctx->ncand : 0;
    out->first = first;
    out->page_size = ctx->page_size;
    out->count = 0;
    out->label = ctx->cllabel;
    out->label_len = ctx->clkind ? ctx->cllabel_len : 0;
    out->reading = ctx->rbuf;
    out->reading_len = (ctx->clkind == DIME_CL_CONVERT) ? ctx->convlen : 0;
    if (ctx->clkind && first < ctx->ncand)
        out->count = (dime_u8)(ctx->ncand - first < ctx->page_size ? ctx->ncand - first
                                                                   : ctx->page_size);
}

const dime_char32 *dime_candidate(const dime_ctx *ctx, dime_u16 index, dime_u8 *len)
{
    if (!ctx->clkind || index >= ctx->ncand) return 0;
    if (len) *len = ctx->cands[index].vlen;
    return ctx->cands[index].v;
}

int dime_set_page_size(dime_ctx *ctx, dime_u8 n)
{
    if (n < 1 || n > DIME_PAGE_MAX) return DIME_E_RANGE;
    ctx->page_size = n;
    ctx->cpage = 0;
    return DIME_OK;
}

dime_u8 dime_get_status(const dime_ctx *ctx, const dime_char32 **text, dime_u8 *len)
{
    if (text) *text = ctx->msg;
    if (len) *len = ctx->status ? ctx->msglen : 0;
    return ctx->status;
}

/* ============================ 學習表 / user dictionary =====================
 * 'DIMEUSR1' u16le 筆數 u16le 0，每筆 52 位元組：
 *   u8 音節數, u8 字數, u8 種類, u8 0, u16le phones[8], u32le 字[8]
 * 總長不超過 12 + 100 x 52 = 5212，所以位移以 u16 運算（不用 32 位元除法）。
 * 'DIMEUSR1', u16le count, u16le 0, then 52 bytes for each entry:
 *   u8 syllables, u8 characters, u8 type, u8 0, u16le phones[8], u32le characters[8]
 * The whole is at most 5212 bytes, so offsets fit u16 and need no 32-bit division.
 * ------------------------------------------------------------------------- */
#define UHDR  12                                    /* 表頭 / header */
#define UREC  (4 + 2 * DIME_MAX_SPAN + 4 * DIME_CAND_LEN)

/* 一筆 <-> 52 位元組 / one entry to and from its 52 bytes */
static void usr_pack(const dime_usr *u, dime_u8 *b)
{
    dime_u8 k;
    b[0] = u->len; b[1] = u->vlen; b[2] = u->type; b[3] = 0;
    for (k = 0; k < DIME_MAX_SPAN; k++) dime_wr16le(b + 4 + 2 * k, u->phones[k]);
    for (k = 0; k < DIME_CAND_LEN; k++) dime_wr32le(b + 4 + 2 * DIME_MAX_SPAN + 4 * k, u->v[k]);
}

static void usr_unpack(dime_usr *u, const dime_u8 *b)
{
    dime_u8 k;
    u->len = b[0]; u->vlen = b[1]; u->type = b[2]; u->pad = 0;
    for (k = 0; k < DIME_MAX_SPAN; k++) u->phones[k] = dime_rd16(b + 4 + 2 * k, 0);
    for (k = 0; k < DIME_CAND_LEN; k++) u->v[k] = dime_rd32(b + 4 + 2 * DIME_MAX_SPAN + 4 * k, 0);
}

dime_bool dime_userdict_dirty(const dime_ctx *ctx) { return ctx->udirty; }

dime_u32 dime_userdict_bytes(const dime_ctx *ctx)
{
    return ctx->nusr ? UHDR + dime_mul32x16(ctx->nusr, UREC) : 0;
}

/* 每次呼叫都從 off 算出是表頭還是第幾筆的第幾個位元組，所以不需要記住讀到哪裡。
   讀到最後一個位元組時清掉 dirty 旗標。
   Each call works out from off whether it is in the header or which byte of which entry it needs, so
   no position is kept.  Reading the last byte clears dirty. */
dime_u16 dime_userdict_read(dime_ctx *ctx, dime_u32 off, void *dst, dime_u16 n)
{
    dime_u32 total = dime_userdict_bytes(ctx);
    dime_u8 *d = (dime_u8 *)dst, rec[UREC];
    dime_u16 got = 0, o, e, f;
    if (off >= total) return 0;
    if (n > total - off) n = (dime_u16)(total - off);
    o = (dime_u16)off;
    while (got < n) {
        if (o < UHDR) {
            dime_u8 h[UHDR];
            dime_memcpy(h, "DIMEUSR1", 8);
            dime_wr16le(h + 8, ctx->nusr);
            h[10] = h[11] = 0;
            d[got++] = h[o++];
            continue;
        }
        e = (dime_u16)((o - UHDR) / UREC);
        f = (dime_u16)((o - UHDR) % UREC);
        usr_pack(&ctx->usr[e], rec);
        while (f < UREC && got < n) { d[got++] = rec[f++]; o++; }
    }
    if (off + n >= total) ctx->udirty = 0;
    return got;
}

/* 依序寫入；暫存在 arena 剩下的空間（和暫存區重疊），dime_userdict_end 才套用。只能在沒有組字時呼叫。
   Bytes must arrive in order.  They are staged in the free arena, which overlaps the scratch area,
   and applied by dime_userdict_end; call this only while nothing is being composed. */
int dime_userdict_write(dime_ctx *ctx, dime_u32 off, const void *src, dime_u16 n)
{
    dime_u8 *stage = ctx->scr;              /* arena 剩下的空間 / free arena tail */
    dime_u32 max = ctx->arena_size - ctx->arena_used;
    if (off == 0) ctx->uload = 0;
    if (off != ctx->uload) return DIME_E_RANGE;
    if (max > UHDR + (dime_u32)DIME_USR_MAX * UREC) max = UHDR + (dime_u32)DIME_USR_MAX * UREC;
    if (off + n > max) n = (dime_u16)(max - off);          /* 多的筆數丟掉 / extra dropped */
    dime_memcpy(stage + (dime_u16)off, src, n);
    ctx->uload += n;
    return DIME_OK;
}

/* 檢查並套用；檔案不完整時只取完整的筆數，內容不合理的跳過（檔案可能損壞）。
   Check and apply.  A truncated file yields its complete entries, and entries that make no sense
   are skipped, since the file may be damaged. */
int dime_userdict_end(dime_ctx *ctx)
{
    const dime_u8 *stage = ctx->scr;
    dime_u16 cnt, k, ok = 0;
    if (!ctx->usr) return DIME_E_NOTARGET;
    if (ctx->uload < UHDR || dime_memcmp(stage, "DIMEUSR1", 8)) return DIME_E_FORMAT;
    cnt = dime_rd16(stage + 8, 0);
    if (cnt > DIME_USR_MAX) cnt = DIME_USR_MAX;
    if (UHDR + dime_mul32x16(cnt, UREC) > ctx->uload)
        cnt = (dime_u16)((dime_u16)(ctx->uload - UHDR) / UREC);   /* uload <= 5212 */
    for (k = 0; k < cnt; k++) {
        dime_usr u;
        usr_unpack(&u, stage + UHDR + k * UREC);
        if (!u.len || u.len > DIME_MAX_SPAN || u.vlen > DIME_CAND_LEN || u.type > 1) continue;
        ctx->usr[ok++] = u;
    }
    ctx->nusr = ok;
    ctx->udirty = 0;
    ctx->uload = 0;
    dime_memset(ctx->scr, 0, ctx->scr_need);
    return DIME_OK;
}
