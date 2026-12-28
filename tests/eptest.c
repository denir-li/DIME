/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * eptest.c - EPOC 前端（epglue.c）的 host 測試 / host test of the EPOC glue
 *
 *   eptest [--cp CODEPAGE.DTB] [--bar] TABLE.DTB ... < keys
 *
 * 從標準輸入讀 BIOS 形式的按鍵（K ax sh，和 dimehost 相同），轉成 EPOC 的按鍵（字元或
 * EP_K_*，加上 EP_SHIFT/CTRL/FUNC）交給 ep_key，並模擬接收的編輯器：
 *   - 檢查事件順序（STARTED -> CHANGED... -> STOPPED）、游標與分段不超出字串，
 *     窄字元版也不能切在雙位元組字中間；
 *   - 每個鍵後印出 P <組字中的文字單位，十六進位>（inline 模式）與 BAR <底部列>；
 *   - 結束時印出 OUT <送出的文字單位 + 沒被用掉的鍵，十六進位>。
 * --cp 給了就是窄字元版（ER5），否則是 Unicode 版（ER5U/ER6）。
 *
 * Reads keys in BIOS form from stdin (K ax sh, as dimehost does), turns them into EPOC keys for ep_key, and plays
 * the receiving editor: it checks the order of events, that the caret and segments stay inside the text, and that
 * no double-byte character is split.  After each key it prints P <composition in hex> for inline mode and BAR
 * <bottom bar>, and at the end OUT <committed units and unused keys in hex>.  --cp selects a narrow build.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "epglue.h"

#define NT 9
static unsigned char *tab[NT]; static unsigned long tsz[NT];
/* 核心的 read 回呼 / the core's read callback */
static int rd(void *u, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    (void)u;
    if (t >= NT || !tab[t] || off + len > tsz[t]) return -1;
    memcpy(dst, tab[t] + off, len);
    return 0;
}
static ep_ime E;
/* 核心的 can_output 回呼 / the core's can_output callback */
static dime_bool can_out(void *u, dime_char32 c) { (void)u; return ep_can_output(&E, c); }

static dime_u16 out[1 << 16]; static size_t outn;
static dime_u16 pre[4096]; static int prelen, active, errors, committed, narrow, utf8;

/* 事件順序不對 / report a bad event sequence */
static void fail(const char *m) { fprintf(stderr, "event error: %s\n", m); errors++; }

/* 窄字元版：o 不能落在雙位元組字的第二個位元組 / not inside a DBCS pair */
static int boundary(const dime_u16 *s, int len, int o)
{
    int i = 0;
    if (o < 0 || o > len) return 0;
    if (utf8) return o == len || (s[o] & 0xC0) != 0x80;              /* 不在 UTF-8 的後續位元組 / not a continuation byte */
    if (!narrow) return o == len || (s[o] & 0xFC00) != 0xDC00;
    while (i < o) i += s[i] >= 0x80 ? 2 : 1;
    return i == o;
}

/* 檢查事件順序並累積送出的文字 / check the order of events and collect committed text */
static void on_event(void *user, const ep_event *e)
{
    int k;
    (void)user;
    if (e->op == EP_STARTED) { if (active) fail("STARTED twice"); active = 1; committed = 0; prelen = 0; return; }
    if (e->op == EP_STOPPED) { if (!active) fail("STOPPED without STARTED"); active = 0; prelen = 0; return; }
    if (!active) fail("CHANGED outside composition");
    if (committed) fail("CHANGED after commit");
    for (k = 0; k < e->nseg; k++)
        if (!boundary(e->text, e->len, e->sstart[k]) || !boundary(e->text, e->len, e->send[k]) ||
            e->sstart[k] > e->send[k]) fail("bad segment");
    if (!boundary(e->text, e->len, e->caret)) fail("bad caret");
    if (e->confirmed) {
        memcpy(out + outn, e->text, (size_t)e->len * 2); outn += (size_t)e->len;
        committed = 1; prelen = 0;
    } else {
        if (!E.inl) fail("preedit in bar mode");
        memcpy(pre, e->text, (size_t)e->len * 2); prelen = e->len;
    }
}

/* BIOS 形式 -> EPOC 按鍵 / BIOS-style key -> EPOC key code and modifiers */
static unsigned epoc_key(unsigned ax, unsigned sh, unsigned *mods)
{
    unsigned al = ax & 0xFF, ah = ax >> 8;
    *mods = 0;
    if (sh & 3) *mods |= EP_SHIFT;
    if (sh & 4) *mods |= EP_CTRL;
    if (sh & 8) *mods |= EP_FUNC;
    if (ax == 0x1C0D) return EP_K_ENTER;
    if (ax == 0x011B) return EP_K_ESC;
    if (ax == 0x0E08) return EP_K_BKSP;
    if (ax == 0x0F09) return EP_K_TAB;
    if (al == 0 || al == 0xE0) {
        if (ah >= 0x78 && ah <= 0x81) return '0' + (ah - 0x77) % 10;     /* Alt+n 換成 Psion+n / becomes Psion+n */
        switch (ah) {
        case 0x48: return EP_K_UP;   case 0x50: return EP_K_DOWN;
        case 0x4B: return EP_K_LEFT; case 0x4D: return EP_K_RIGHT;
        case 0x47: return EP_K_HOME; case 0x4F: return EP_K_END;
        case 0x49: return EP_K_PGUP; case 0x51: return EP_K_PGDN;
        case 0x52: return EP_K_INS;  case 0x53: return EP_K_DEL;
        }
        if (ah >= 0x3B && ah <= 0x44) return EP_K_F1 + (ah - 0x3B);
        return 0;
    }
    if ((sh & 4) && al < 0x20) return al;                               /* Ctrl+字母 */
    return al;
}

/* 以十六進位印出單位 / print units in hex */
static void hex(const char *tag, const dime_u16 *s, size_t n)
{
    size_t k;
    printf("%s", tag);
    for (k = 0; k < n; k++) printf("%04X", s[k]);
    printf("\n");
}

/* 接上一個 UTF-8 字 / append a character as UTF-8 */
static void putu8(char *o, size_t *n, dime_char32 c)
{
    if (c < 0x80) o[(*n)++] = (char)c;
    else if (c < 0x800) { o[(*n)++] = (char)(0xC0 | c >> 6); o[(*n)++] = (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o[(*n)++] = (char)(0xE0 | c >> 12); o[(*n)++] = (char)(0x80 | ((c >> 6) & 63));
                            o[(*n)++] = (char)(0x80 | (c & 63)); }
    else { o[(*n)++] = (char)(0xF0 | c >> 18); o[(*n)++] = (char)(0x80 | ((c >> 12) & 63));
           o[(*n)++] = (char)(0x80 | ((c >> 6) & 63)); o[(*n)++] = (char)(0x80 | (c & 63)); }
}

/* 讀一個字表 / load a table */
static int load(const char *p, int t)
{
    FILE *f = fopen(p, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END); tsz[t] = (unsigned long)ftell(f); fseek(f, 0, SEEK_SET);
    tab[t] = malloc(tsz[t]);
    if (fread(tab[t], 1, tsz[t], f) != tsz[t]) return -1;
    fclose(f);
    return 0;
}

/* 游標前後一個 UTF-8 字的長度（一次刪掉整個字）/ length of the UTF-8 character beside the cursor */
static int utf8char(void)
{
    static const struct { const char *t; int prev, next; } k[] = {
        { "", 0, 0 }, { "a", 1, 1 }, { "ab", 1, 1 },
        { "\xE4\xB8\xAD", 3, 3 }, { "a\xE4\xB8\xAD", 3, 1 }, { "\xE4\xB8\xAD" "a", 1, 3 },
        { "\xC3\xA9", 2, 2 }, { "\xF0\xA0\x80\x80", 4, 4 },
        { "\xE4\xB8", 1, 1 }, { "\xB8\xAD", 1, 1 }, { "\xE9", 1, 1 },          /* 不完整、Latin-1 / broken, Latin-1 */
        { "\xAD\xE4\xB8\xAD", 3, 1 }, { "\xE4\xB8\xAD\xAD", 1, 3 }, { "\xC0\x80", 1, 1 } };
    int i, bad = 0;
    for (i = 0; i < (int)(sizeof k / sizeof k[0]); i++) {
        const dime_u8 *t = (const dime_u8 *)k[i].t;
        int n = (int)strlen(k[i].t);
        if (ep_utf8_prev(t, n) == k[i].prev && ep_utf8_next(t, n) == k[i].next) continue;
        printf("utf8char %d: %d %d\n", i, ep_utf8_prev(t, n), ep_utf8_next(t, n));
        bad++;
    }
    printf("utf8char: %s\n", bad ? "FAILED" : "ok");
    return bad != 0;
}

/* 符號鍵的修飾鍵（ep_symbol）/ modifiers of symbol keys */
static int symbols(dime_ctx *ctx)
{
    static const struct { unsigned code, mods, scan, wcode, wmods; } k[] = {
        { '/', EP_SHIFT, ',', '/', 0 },         /* 5mx：Shift+, 是 / = ㄥ */
        { ';', EP_FUNC, 'L', ';', 0 },          /* 5mx：Fn+L = ㄤ */
        { '-', EP_FUNC, 'O', '-', 0 },          /* 5mx：Fn+O = ㄦ */
        { '"', EP_FUNC, '0', '"', EP_SHIFT },   /* OsariS：Fn+0 -> 、 / types the enumeration comma */
        { '<', EP_FUNC, '5', '<', EP_SHIFT },   /* 5mx：Fn+5 -> ， */
        { ':', EP_FUNC, '\'', ':', EP_SHIFT },
        { '#', EP_FUNC, '2', '#', EP_SHIFT },    /* 沒在組字：就是 # / not composing: just # */
        { '2', EP_FUNC, 'W', '2', 0 },          /* Revo：Fn+字母 = 數字，用來選字 / digits, to pick candidates */
        { '2', EP_FUNC, '2', '2', EP_FUNC },    /* 加詞 / add a phrase */
        { 'A', EP_SHIFT, 'A', 'A', EP_SHIFT }, { ' ', EP_SHIFT, ' ', ' ', EP_SHIFT },
        { '/', EP_CTRL | EP_SHIFT, ',', '/', EP_CTRL | EP_SHIFT },
        { EP_K_LEFT, EP_FUNC, 0, EP_K_LEFT, EP_FUNC } };
    int i, bad = 0;
    ep_init(&E, ctx, 0, on_event, 0);
    for (i = 0; i < (int)(sizeof k / sizeof k[0]); i++) {
        unsigned m = k[i].mods, c = ep_symbol(&E, k[i].code, &m, k[i].scan);
        if (c == k[i].wcode && m == k[i].wmods) continue;
        printf("symbol %d: %X %X\n", i, c, m);
        bad++;
    }
    printf("symbols: %s\n", bad ? "FAILED" : "ok");
    return bad != 0;
}

/* 從 stdin 讀按鍵，印出事件的結果 / read keys from stdin and print what the events add up to */
int main(int argc, char **argv)
{
    static dime_env env;
    dime_ctx *ctx;
    char line[256];
    const char *cp = 0;
    int i, nt = 0, inl = 1;
    env.read = rd;
    env.can_output = can_out;
    ctx = dime_init(malloc(dime_ctx_size()), dime_ctx_size(), &env);
    if (argc == 2 && !strcmp(argv[1], "--utf8char")) return utf8char();
    if (argc == 3 && !strcmp(argv[1], "--symbols"))
        return load(argv[2], 0) < 0 || dime_attach(ctx, 0) < 0 || symbols(ctx);
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--cp") && i + 1 < argc) { cp = argv[++i]; continue; }
        if (!strcmp(argv[i], "--bar")) { inl = 0; continue; }
        if (!strcmp(argv[i], "--utf8")) { utf8 = 1; continue; }
        if (nt >= NT - 1 || load(argv[i], nt) < 0 || dime_attach(ctx, (dime_u16)nt) < 0) {
            fprintf(stderr, "attach %s failed\n", argv[i]); return 1;
        }
        nt++;
    }
    ep_init(&E, ctx, inl, on_event, 0);
    if (utf8) ep_set_utf8(&E);                  /* UniFEP：輸出 UTF-8 / UTF-8 output */
    if (cp) {                                   /* 編碼表只給 epglue，不 attach / not attached */
        if (load(cp, NT - 1) < 0 || ep_set_encoder(&E, rd, 0, NT - 1) < 0) { fprintf(stderr, "bad --cp\n"); return 1; }
        narrow = 1;
    }
    while (fgets(line, sizeof line, stdin)) {
        unsigned ax, sh, mods, code;
        if (sscanf(line, "K %x %x", &ax, &sh) != 2) continue;
        code = epoc_key(ax, sh, &mods);
        if (!ep_key(&E, code, mods) && (ax & 0xFF)) out[outn++] = (dime_u16)(ax & 0xFF);
        if (inl) hex("P ", pre, (size_t)prelen);
        {
            dime_char32 cells[DOS_BARCELLS];
            char o[4 * DOS_BARCELLS + 1];
            size_t on = 0;
            dime_u16 n = ep_bar(&E, cells, 0), k;
            for (k = 0; k < n; k++) putu8(o, &on, cells[k]);
            while (on && o[on - 1] == ' ') on--;
            o[on] = 0;
            printf("BAR %s\n", o);
        }
    }
    hex("OUT ", out, outn);
    ep_deactivate(&E);                          /* 失去焦點：組字要收乾淨 / must close */
    if (active) fail("composition left open");
    if (errors) fprintf(stderr, "%d event errors\n", errors);
    return errors ? 1 : 0;
}
