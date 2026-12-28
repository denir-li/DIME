/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dime_conv.c - 漢字轉碼 / text conversion（見 dime_conv.h、docs/CONV.md）
 *
 * 字形轉換用詞頻切詞：一段字切成詞的方法有很多種，每個詞和單字都有代價（-log 機率），
 * 取總代價最小的切法。「头发」的代價比「头」＋「发」小，所以得到「頭髮」。
 * 表格只收「和逐字轉換結果不同」的詞，其餘的字用紀錄裡最常見的寫法。
 * Script conversion cuts the text into words by frequency: among the many ways to cut a run, each
 * word or single character costs -log of its probability and the cheapest total wins.  头发 as one
 * word costs less than 头 plus 发, so it becomes 頭髮.  Only words whose conversion differs from the
 * character-by-character result are in the table; other characters take the commonest form in
 * their record.
 *
 * 資料流 / data flow:
 *   dime_conv_write -> in8、in16、indb（解碼 decode）-> got -> feed（第 0、1 道 stages）-> put（編碼 encode）
 *
 * 表格可能損壞：讀到的位移、編號一律先檢查，錯了就當作沒有這一筆。
 * Tables may be damaged: every offset and index is checked, a bad one counts as "no entry".
 * ========================================================================== */
#include "dime_conv.h"

#define SKIP 0xFFFFFFFFUL               /* 代價：到不了 / cost: unreachable */

/* 讀 little-endian 數字 / read little-endian numbers */
static dime_u16 g16(const dime_u8 *p) { return (dime_u16)(p[0] | (dime_u16)p[1] << 8); }
static dime_u32 g24(const dime_u8 *p) { return (dime_u32)g16(p) | (dime_u32)p[2] << 16; }
static dime_u32 g32(const dime_u8 *p) { return (dime_u32)g16(p) | (dime_u32)g16(p + 2) << 16; }

/* 讀表格，超出檔案就失敗；成功傳回非 0 / read, refusing to leave the file; nonzero = ok */
static int rd(const dime_cv_table *t, dime_u32 off, void *buf, dime_u16 n)
{
    if (off > t->size || n > t->size - off) return 0;
    return t->read(t->user, off, buf, n);
}

/* ---- 表格 / tables ---- */

/* 每項 1～3 位元組：用加法，68000 沒有 32 位元乘法 / width is 1-3: add, the 68000 has no 32-bit multiply */
static dime_u32 times(dime_u32 v, dime_u8 w)
{
    dime_u32 s = 0;
    while (w--) s += v;
    return s;
}

/* 從表頭 p 取出一張查詢表的位置，確認整張都在檔案裡 / take a lookup table's place from the header and check that it fits the file */
static int trie_ok(const dime_cv_table *t, dime_cv_trie *r, const dime_u8 *p)
{
    r->idx = g32(p); r->pages = g32(p + 4);
    r->nidx = g16(p + 8); r->npages = g16(p + 10);
    r->width = p[12];
    if (r->width != 2 && r->width != 3) return 0;
    if (r->nidx > 4096) return 0;                   /* 到 U+3FFFF / up to U+3FFFF */
    return r->idx <= t->size && (dime_u32)r->nidx * 2 <= t->size - r->idx &&
           r->pages <= t->size && times((dime_u32)r->npages << 6, r->width) <= t->size - r->pages;
}

/* 表頭（56 位元組）：'DIMECNV1'、種類、字碼頁編號、檔案大小、+16 查詢表 a；字碼表 +32 是查詢表 b，
   字形表 +32 是紀錄位移、+36 詞的位移、+40 紀錄數。
   Header, 56 bytes: 'DIMECNV1', kind, code page, file size, lookup table a at +16.  A character set
   has table b at +32; a script table has the record offset at +32, phrase offset at +36 and record
   count at +40. */
int dime_cv_open(dime_cv_table *t, dime_cv_read read, void *user, dime_u32 size)
{
    static DIME_ROM char magic[8] = { 'D', 'I', 'M', 'E', 'C', 'N', 'V', '1' };
    dime_u8 h[56];
    int i;
    t->read = read; t->user = user; t->size = size;
    if (!rd(t, 0, h, sizeof h)) return DIME_CV_E_READ;
    for (i = 0; i < 8; i++) if (h[i] != (dime_u8)magic[i]) return DIME_CV_E_FORMAT;
    if (g32(h + 12) != size) return DIME_CV_E_FORMAT;   /* 檔案不完整 / truncated */
    t->kind = h[8];
    t->cpnum = g16(h + 10);
    t->rec = t->phr = 0; t->nrec = 0;
    if (!trie_ok(t, &t->a, h + 16)) return DIME_CV_E_FORMAT;
    if (t->kind == DIME_CVK_CHARSET)
        return trie_ok(t, &t->b, h + 32) && t->b.width == 2 ? 0 : DIME_CV_E_FORMAT;
    if (t->kind != DIME_CVK_SCRIPT || t->a.width != 2) return DIME_CV_E_FORMAT;
    t->rec = g32(h + 32); t->phr = g32(h + 36); t->nrec = g16(h + 40);
    if (t->rec > size || (dime_u32)t->nrec * 8 > size - t->rec || t->phr > size) return DIME_CV_E_FORMAT;
    return 0;
}

/* 查一個 key，沒有就傳回 0 / look up a key, 0 = none */
static dime_u32 look(const dime_cv_table *t, const dime_cv_trie *r, dime_u32 key)
{
    dime_u8 b[4];
    dime_u16 pg;
    if (key >> 6 >= r->nidx || !rd(t, r->idx + (key >> 6) * 2, b, 2)) return 0;
    pg = g16(b);
    if (!pg || pg > r->npages) return 0;            /* 第 0 頁＝空白，不存 / page 0 is empty and not stored */
    if (!rd(t, r->pages + times(((dime_u32)(pg - 1) << 6) + (key & 63), r->width), b, r->width)) return 0;
    return r->width == 2 ? g16(b) : g24(b);
}

dime_char32 dime_cv_decode(const dime_cv_table *t, dime_u16 code)
{
    return t->kind == DIME_CVK_CHARSET ? look(t, &t->a, code) : 0;
}

/* 各字碼頁對同一個符號選了不同的 Unicode，找不到時互相替代
   code pages disagree on the Unicode value of some symbols: try the twin */
static DIME_ROM dime_u16 twins[][2] = {
    { 0x00B7, 0x2027 }, { 0x00B7, 0x30FB }, { 0x2027, 0x00B7 }, { 0x2027, 0x30FB },   /* · ‧ ・ • */
    { 0x30FB, 0x2027 }, { 0x30FB, 0x00B7 }, { 0x2022, 0x2027 }, { 0x2022, 0x00B7 }, { 0x2022, 0x30FB },
    { 0x301C, 0xFF5E }, { 0xFF5E, 0x301C }, { 0x2014, 0x2015 }, { 0x2015, 0x2014 },   /* 〜 ～ — ― */
    { 0x2500, 0x2014 }, { 0x2212, 0xFF0D }, { 0xFF0D, 0x2212 }, { 0x2225, 0x2016 },
    { 0x2016, 0x2225 }, { 0x00A5, 0xFFE5 }, { 0xFFE5, 0x00A5 }, { 0x00A2, 0xFFE0 },
    { 0xFFE0, 0x00A2 }, { 0x00A3, 0xFFE1 }, { 0xFFE1, 0x00A3 }, { 0x00AC, 0xFFE2 },
    { 0xFFE2, 0x00AC }, { 0x2026, 0x22EF }, { 0x22EF, 0x2026 }
};

dime_u16 dime_cv_encode(const dime_cv_table *t, dime_char32 c)
{
    dime_u16 v;
    dime_u8 i;
    if (t->kind != DIME_CVK_CHARSET) return 0;
    if (c < 0x80) return (dime_u16)c;
    v = (dime_u16)look(t, &t->b, c);
    for (i = 0; !v && i < sizeof twins / sizeof twins[0]; i++)
        if (twins[i][0] == c) v = (dime_u16)look(t, &t->b, twins[i][1]);
    return v;
}

/* ---- 輸出 / output ---- */

/* 把一個字編碼成目標格式送出。目標是字碼表而表裡沒有這個字時計入 lost，寫成 &#x...; 或「?」；
   U+FFFD 是解碼失敗的記號，這時一律寫「?」。
   Encode one character and pass it on.  When the target is a code page without this character, it
   counts as lost and becomes &#x...; or '?'; U+FFFD, the mark of a decoding failure, is then
   always '?'. */
static void put(dime_conv *c, dime_char32 u)
{
    dime_u8 b[12];
    dime_u16 n = 0, v;
    if (c->to == DIME_CV_UTF8) {
        if (u < 0x80) b[n++] = (dime_u8)u;
        else if (u < 0x800) b[n++] = (dime_u8)(0xC0 | u >> 6);
        else if (u < 0x10000UL) { b[n++] = (dime_u8)(0xE0 | u >> 12); b[n++] = (dime_u8)(0x80 | (u >> 6 & 63)); }
        else {
            b[n++] = (dime_u8)(0xF0 | u >> 18); b[n++] = (dime_u8)(0x80 | (u >> 12 & 63));
            b[n++] = (dime_u8)(0x80 | (u >> 6 & 63));
        }
        if (u >= 0x80) b[n++] = (dime_u8)(0x80 | (u & 63));
    } else if (c->to != DIME_CV_TABLE) {
        dime_u16 w[2];
        dime_u8 k, nw = 1, be = c->to == DIME_CV_UTF16BE;
        w[0] = (dime_u16)u;
        if (u >= 0x10000UL) {
            w[0] = (dime_u16)(0xD800U + ((u - 0x10000UL) >> 10));
            w[1] = (dime_u16)(0xDC00U + (u & 0x3FF)); nw = 2;
        }
        for (k = 0; k < nw; k++) {
            b[n++] = (dime_u8)(be ? w[k] >> 8 : w[k] & 0xFF);
            b[n++] = (dime_u8)(be ? w[k] & 0xFF : w[k] >> 8);
        }
    } else {
        v = dime_cv_encode(c->tt, u);
        if (!v && u) {
            c->lost++;
            if ((c->flags & DIME_CV_NCR) && u != 0xFFFDUL) {
                dime_u8 s = 20;
                b[n++] = '&'; b[n++] = '#'; b[n++] = 'x';
                while (s && !(u >> s)) s = (dime_u8)(s - 4);
                for (;; s = (dime_u8)(s - 4)) {
                    dime_u8 d = (dime_u8)(u >> s & 15);
                    b[n++] = (dime_u8)(d < 10 ? '0' + d : 'A' + d - 10);
                    if (!s) break;
                }
                b[n++] = ';';
            } else b[n++] = '?';
        } else {
            if (v > 0xFF) b[n++] = (dime_u8)(v >> 8);
            b[n++] = (dime_u8)v;
        }
    }
    c->out(c->user, b, n);
}

/* ---- 字形轉換 / script conversion ---- */

static void feed(dime_conv *c, dime_u8 k, dime_char32 u);

/* 從第 i 個字起是不是 e 這個詞（長 len）。第一個字由紀錄決定，不必比。
   Does phrase e, len characters long, match from character i?  The record already settled the first
   character. */
static int match(const dime_cv_stage *s, dime_u16 i, const dime_u8 *e, dime_u8 len)
{
    dime_u8 k;
    for (k = 1; k < len; k++) if (s->ch[i + k] != g16(e + 3 + (k - 1) * 2)) return 0;
    return 1;
}

/* 決定第 k 道累積的字並送到下一道；all = 0 時留下最後兩個最長詞的範圍，因為後面的字可能改變切法。
   紀錄（8 位元組）：u24 單獨出現時的寫法（0 = 不變）、u16 代價、u24 第一個詞的位移（0 = 沒有）。
   Settle what stage k has collected and hand it to the next stage.  With all = 0 the last two maximum
   phrase lengths stay behind, since later characters may change the cut.  A record is 8 bytes: u24
   form used on its own (0 = unchanged), u16 cost, u24 offset of its first phrase (0 = none). */
static void decide(dime_conv *c, dime_u8 k, int all)
{
    dime_cv_stage *s = &c->st[k];
    dime_u16 n = s->n, i, j, end;
    dime_u8 r[8], e[64], have, at;                      /* 一個詞最多 33 位元組 / a phrase is at most 33 bytes */
    dime_u32 off, w, back;
    /* 往前算到每個位置的最小代價 / forward: cheapest cost to reach each position */
    for (i = 1; i <= n; i++) s->cost[i] = SKIP;
    s->cost[0] = 0;
    for (i = 0; i < n; i++) {
        dime_u32 base = s->cost[i];
        off = 0; w = 0;
        if (rd(s->t, s->t->rec + (dime_u32)(s->rec[i] - 1) * 8, r, 8)) { w = g16(r + 3); off = g24(r + 5); }
        have = 0; at = 0;
        while (off) {                                   /* 詞：len, 代價, 其餘的字, 轉換結果；len = 0 結束 / phrase: len, cost, other characters, result; 0 ends */
            const dime_u8 *p;
            dime_u8 len, sz;
            if (at >= have || (e[at] && at + 1 + e[at] * 4 > have)) {               /* 一次讀一段 / read in chunks */
                dime_u32 left = s->t->size - s->t->phr;
                if (off >= left) break;
                have = (dime_u8)(left - off < sizeof e ? left - off : sizeof e);
                at = 0;
                if (!rd(s->t, s->t->phr + off, e, have)) break;
            }
            p = e + at; len = p[0];
            if (len < 2 || len > DIME_CV_MAXWORD) break;
            sz = (dime_u8)(1 + len * 4);
            if (at + sz > have) break;
            if (i + len <= n && base + g16(p + 1) < s->cost[i + len] && match(s, i, p, len)) {
                s->cost[i + len] = base + g16(p + 1);
                s->phr[i + len] = off; s->len[i + len] = len;
            }
            off += sz; at = (dime_u8)(at + sz);
        }
        if (base + w < s->cost[i + 1]) { s->cost[i + 1] = base + w; s->phr[i + 1] = 0; s->len[i + 1] = 1; }
    }
    /* 從最後往回走，把路徑反過來記 / walk back and turn the path around */
    back = 0;
    for (j = n; j; j = i) {
        i = (dime_u16)(j - s->len[j]);
        s->cost[j] = back;                              /* 這個詞之後的下一站 / where the next word ends */
        back = j;
    }
    s->cost[0] = back;
    /* 沿著路徑送出；詞的結果讀不到時照原字送出 / emit along the path; an unreadable result leaves the text as it was */
    end = all ? n : (dime_u16)(n - DIME_CV_MAXWORD * 2);
    for (i = 0; i < n && i <= end; ) {
        j = (dime_u16)s->cost[i];
        if (j <= i || j > n) break;
        if (!all && j > end) break;
        if (s->phr[j]) {
            dime_u8 len = s->len[j], q;
            off = s->t->phr + s->phr[j] + 3 + (dime_u32)(len - 1) * 2;
            if (rd(s->t, off, e, (dime_u16)(len * 2)))
                for (q = 0; q < len; q++) feed(c, (dime_u8)(k + 1), g16(e + q * 2));
            else for (q = 0; q < len; q++) feed(c, (dime_u8)(k + 1), s->ch[i + q]);
        } else {
            dime_char32 u = s->ch[i];
            if (rd(s->t, s->t->rec + (dime_u32)(s->rec[i] - 1) * 8, r, 3) && g24(r)) u = g24(r);
            feed(c, (dime_u8)(k + 1), u);
        }
        i = j;
    }
    /* 沒送出的移到前面 / move what is left to the front */
    for (j = 0; i < n; i++, j++) { s->ch[j] = s->ch[i]; s->rec[j] = s->rec[i]; }
    s->n = j;
}

/* 一個字進入第 k 道；過了最後一道就輸出。和 decide 互相呼叫，深度不超過道數。
   One character enters stage k; past the last stage it is output.  feed and decide call each other,
   no deeper than the number of stages. */
static void feed(dime_conv *c, dime_u8 k, dime_char32 u)
{
    dime_cv_stage *s;
    dime_u16 r;
    if (k >= c->nst) { put(c, u); return; }
    s = &c->st[k];
    r = (dime_u16)look(s->t, &s->t->a, u);
    if (!r || r > s->t->nrec) {                         /* 不會變也不在任何詞裡：前面的可以決定了 / unchanged and in no phrase: a boundary */
        if (s->n) decide(c, k, 1);
        feed(c, (dime_u8)(k + 1), u);
        return;
    }
    if (s->n == DIME_CV_SEG) decide(c, k, 0);
    s->ch[s->n] = u; s->rec[s->n++] = r;
}

/* ---- 輸入 / input ---- */

/* 解出一個字：處理開頭的 BOM，再交給第一道 / a decoded character: deal with a BOM, then enter stage 0 */
static void got(dime_conv *c, dime_char32 u)
{
    if (!c->started) {
        c->started = 1;
        if ((c->flags & DIME_CV_BOM) && c->to != DIME_CV_TABLE) put(c, 0xFEFFUL);
        if (u == 0xFEFFUL && c->from != DIME_CV_TABLE) return;      /* 原有的 BOM 拿掉 / drop the source's BOM */
    }
    c->chars++;
    feed(c, 0, u);
}

/* 解不開：計數並以 U+FFFD 代替 / undecodable: count it and substitute U+FFFD */
static void bad(dime_conv *c) { c->bad++; got(c, 0xFFFDUL); }

static void in8(dime_conv *c, dime_u8 b)                /* UTF-8；過長編碼、代理字、超出範圍都算錯 / overlong forms, surrogates and out-of-range values are errors */
{
    dime_u8 need, k;
    dime_u32 u;
    if (c->npend && (b & 0xC0) != 0x80) { c->npend = 0; bad(c); }
    if (!c->npend) {
        if (b < 0x80) { got(c, b); return; }
        if (b < 0xC2 || b > 0xF4) { bad(c); return; }
        c->pend[c->npend++] = b;
        return;
    }
    c->pend[c->npend++] = b;
    b = c->pend[0];
    need = (dime_u8)(b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4);
    if (c->npend < need) return;
    u = b & (0x7F >> need);
    for (k = 1; k < need; k++) u = u << 6 | (c->pend[k] & 0x3F);
    c->npend = 0;
    if ((need == 3 && u < 0x800) || (need == 4 && u < 0x10000UL) || u > 0x10FFFFUL || (u >= 0xD800UL && u < 0xE000UL)) bad(c);
    else got(c, u);
}

static void in16(dime_conv *c, dime_u8 b)               /* UTF-16；pend 先放前一半的代理字 / pend holds the first surrogate */
{
    dime_u16 w, h;
    dime_u8 be = c->from == DIME_CV_UTF16BE;
    c->pend[c->npend++] = b;
    if (c->npend & 1) return;
    w = (dime_u16)(be ? c->pend[c->npend - 2] << 8 | b : b << 8 | c->pend[c->npend - 2]);
    if (c->npend == 4) {
        h = (dime_u16)(be ? c->pend[0] << 8 | c->pend[1] : c->pend[1] << 8 | c->pend[0]);
        c->npend = 0;
        if (w >= 0xDC00U && w < 0xE000U) { got(c, 0x10000UL + ((dime_u32)(h & 0x3FF) << 10) + (w & 0x3FF)); return; }
        bad(c);                                         /* 前一個落單 / an unpaired surrogate */
        if (w >= 0xD800U && w < 0xDC00U) { c->pend[0] = c->pend[2]; c->pend[1] = c->pend[3]; c->npend = 2; return; }
    } else if (w >= 0xD800U && w < 0xDC00U) return;     /* 等後半 / wait for the other half */
    c->npend = 0;
    if (w >= 0xDC00U && w < 0xE000U) bad(c); else got(c, w);
}

static void indb(dime_conv *c, dime_u8 b)               /* 字碼表：單位元組查不到就當前導位元組 / a table: a byte with no entry of its own is a lead byte */
{
    dime_char32 u;
    if (!c->npend) {
        if (b < 0x80) got(c, b);
        else if ((u = dime_cv_decode(c->tf, b)) != 0) got(c, u);
        else c->pend[c->npend++] = b;
        return;
    }
    c->npend = 0;
    u = dime_cv_decode(c->tf, (dime_u16)((dime_u16)c->pend[0] << 8 | b));
    if (u) { got(c, u); return; }
    bad(c);
    if (b < 0x80) got(c, b);                            /* 前一個位元組落單，ASCII 不要跟著丟 / keep the ASCII */
}

/* ---- API ---- */

int dime_conv_init(dime_conv *c, dime_u8 from, const dime_cv_table *tf, dime_u8 to, const dime_cv_table *tt,
                   dime_cv_out out, void *user)
{
    if (from > DIME_CV_UTF16BE || to > DIME_CV_UTF16BE) return -1;
    if (from == DIME_CV_TABLE && (!tf || tf->kind != DIME_CVK_CHARSET)) return -1;
    if (to == DIME_CV_TABLE && (!tt || tt->kind != DIME_CVK_CHARSET)) return -1;
    c->from = from; c->to = to; c->tf = tf; c->tt = tt;
    c->out = out; c->user = user;
    c->nst = c->flags = c->started = c->npend = 0;
    c->chars = c->bad = c->lost = 0;
    return 0;
}

int dime_conv_script(dime_conv *c, const dime_cv_table *t)
{
    if (c->nst >= 2 || !t || t->kind != DIME_CVK_SCRIPT) return -1;
    c->st[c->nst].t = t;
    c->st[c->nst++].n = 0;
    return 0;
}

void dime_conv_write(dime_conv *c, const dime_u8 *p, dime_u16 n)
{
    while (n--) {
        if (c->from == DIME_CV_UTF8) in8(c, *p++);
        else if (c->from == DIME_CV_TABLE) indb(c, *p++);
        else in16(c, *p++);
    }
}

void dime_conv_end(dime_conv *c)
{
    dime_u8 k;
    if (c->npend) { c->npend = 0; bad(c); }
    for (k = 0; k < c->nst; k++) if (c->st[k].n) decide(c, k, 1);
}
