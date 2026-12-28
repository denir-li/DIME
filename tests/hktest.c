/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * hktest.c - Haiku 前端（hkglue.c）的 host 測試 / host test of the Haiku glue
 *
 * 從標準輸入讀 BIOS 形式的按鍵（K ax sh，和 dimehost 相同），轉成 Haiku 的 B_KEY_DOWN 欄位
 * 交給 hk_key，並模擬一個接收 inline 組字的程式：
 *   - 檢查事件順序（STARTED -> CHANGED... -> STOPPED）、位移落在 UTF-8 字元邊界上、
 *     clause 與 selection 不超出字串；
 *   - 每個鍵後印出 P <組字中的字串>；結束時印出 OUT（送出的字 + 沒被用掉的鍵，規則同 dimehost）。
 * Reads K lines, feeds hk_key, simulates an application receiving inline
 * input method events and checks their well-formedness.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hkglue.h"

static unsigned char *tab[8]; static unsigned long tsz[8];
/* 核心的 read 回呼 / the core's read callback */
static int rd(void *u, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    (void)u;
    if (t >= 8 || !tab[t] || off + len > tsz[t]) return -1;
    memcpy(dst, tab[t] + off, len);
    return 0;
}

static char out[1 << 16]; static size_t outn;
static char pre[4096]; static int prelen, active, errors;

/* 位移 o 是不是在字的邊界 / does offset o fall on a character boundary? */
static int boundary(const char *s, int len, int o)
{
    return o >= 0 && o <= len && (o == len || ((unsigned char)s[o] & 0xC0) != 0x80);
}

/* 事件不合規則 / report an invalid event */
static void fail(const char *m) { fprintf(stderr, "event error: %s\n", m); errors++; }

/* 檢查順序與位移，累積送出的文字 / check order and offsets, collect committed text */
static void on_event(void *user, const hk_event *e)
{
    int k;
    (void)user;
    if (e->op == HK_STARTED) { if (active) fail("STARTED twice"); active = 1; prelen = 0; return; }
    if (e->op == HK_STOPPED) { if (!active) fail("STOPPED without STARTED"); active = 0; prelen = 0; return; }
    if (!active) fail("CHANGED outside composition");
    for (k = 0; k < e->nclause; k++)
        if (!boundary(e->str, e->len, e->cstart[k]) || !boundary(e->str, e->len, e->cend[k]) ||
            e->cstart[k] > e->cend[k]) fail("bad clause");
    if (!boundary(e->str, e->len, e->sel0) || !boundary(e->str, e->len, e->sel1)) fail("bad selection");
    if (e->confirmed) {                       /* 送出：接到文字後面 / committed */
        memcpy(out + outn, e->str, (size_t)e->len); outn += (size_t)e->len;
        prelen = 0;
    } else {
        memcpy(pre, e->str, (size_t)e->len); prelen = e->len;
    }
}

/* 圖示的字要和輸入法列的標籤一致 / the icon character must match the bar's label */
static void check_state(hk_ime *h)
{
    static dime_char32 bar[DOS_BARCELLS + 1];
    const dime_char32 *t; dime_u8 n;
    dime_cands cl;
    dime_get_candidates(h->ctx, &cl);
    if (h->dos.chinese && (cl.kind != DIME_CL_NONE || dime_get_status(h->ctx, &t, &n) == DIME_ST_PHRASE_ADDED)) return;
    dos_bar(&h->dos, bar, 0);
    if (hk_state_char(h) != (bar[0] == '[' ? 0x82F1u : bar[1]) &&
        !(bar[0] != '[' && h->dos.chinese && hk_state_char(h) == bar[3])) fail("icon does not match the bar");
}

/* BIOS 形式 -> Haiku B_KEY_DOWN 欄位 / BIOS-style key -> Haiku fields */
static void haiku_fields(unsigned ax, unsigned sh, int *byte, int *raw, int *key, unsigned *mods)
{
    unsigned al = ax & 0xFF, ah = ax >> 8;
    *key = 0; *mods = 0;
    if (sh & 3) *mods |= HK_SHIFT;
    if (sh & 4) *mods |= HK_CONTROL;
    if (sh & 8) *mods |= HK_COMMAND;
    if (ax == 0x1C0D) { *byte = 0x0A; *raw = 0x0A; return; }
    if (ax == 0x011B) { *byte = 0x1B; *raw = 0x1B; return; }
    if (ax == 0x0E08) { *byte = 0x08; *raw = 0x08; return; }
    if (al == 0 || al == 0xE0) {
        if (ah >= 0x78 && ah <= 0x81) { *byte = *raw = '0' + (ah - 0x77) % 10; return; }  /* Alt+n */
        switch (ah) {
        case 0x48: *byte = 0x1E; break; case 0x50: *byte = 0x1F; break;
        case 0x4B: *byte = 0x1C; break; case 0x4D: *byte = 0x1D; break;
        case 0x47: *byte = 0x01; break; case 0x4F: *byte = 0x04; break;
        case 0x49: *byte = 0x0B; break; case 0x51: *byte = 0x0C; break;
        default:  *byte = 0x10; *key = 0x02 + (int)(ah - 0x3B); break;   /* F1..F10 */
        }
        *raw = *byte;
        return;
    }
    *byte = (int)al;
    *raw = (sh & 4) && al < 0x20 ? (int)(al | 0x60) : (al >= 'A' && al <= 'Z' ? (int)(al | 0x20) : (int)al);
}

/* 從 stdin 讀按鍵，印出結果 / read keys from stdin and print the results */
int main(int argc, char **argv)
{
    static dime_env env;
    static hk_ime h;
    dime_ctx *ctx;
    char line[256];
    int i;
    env.read = rd;
    ctx = dime_init(malloc(dime_ctx_size()), dime_ctx_size(), &env);
    for (i = 1; i < argc && i <= 8; i++) {
        FILE *f = fopen(argv[i], "rb");
        fseek(f, 0, SEEK_END); tsz[i - 1] = (unsigned long)ftell(f); fseek(f, 0, SEEK_SET);
        tab[i - 1] = malloc(tsz[i - 1]);
        if (fread(tab[i - 1], 1, tsz[i - 1], f) != tsz[i - 1]) return 1;
        fclose(f);
        if (dime_attach(ctx, (dime_u16)(i - 1)) < 0) { fprintf(stderr, "attach %s failed\n", argv[i]); return 1; }
    }
    hk_init(&h, ctx, on_event, 0);
    while (fgets(line, sizeof line, stdin)) {
        unsigned ax, sh;
        int byte, raw, key;
        unsigned mods;
        if (sscanf(line, "K %x %x", &ax, &sh) != 2) continue;
        haiku_fields(ax, sh, &byte, &raw, &key, &mods);
        if (!hk_key(&h, byte, raw, key, mods) && (ax & 0xFF)) out[outn++] = (char)(ax & 0xFF);
        check_state(&h);
        printf("P %.*s\n", prelen, pre);
    }
    out[outn] = 0;
    printf("OUT %s\n", out);
    if (errors) fprintf(stderr, "%d event errors\n", errors);
    return errors ? 1 : 0;
}
