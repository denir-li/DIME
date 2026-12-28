/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* convfuzz.c - 轉碼核心的耐用測試：損壞的表格、亂數輸入、任意切段（請用 ASan/UBSan 編譯）
   robustness of the conversion core: damaged tables, random input, any chunk size (build with ASan/UBSan)
   convfuzz 次數 字碼表 字形表 字形表 < 文字(UTF-8)  /  convfuzz rounds CHARSET SCRIPT SCRIPT < text */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dime_conv.h"

struct buf { unsigned char *p; dime_u32 n; };
static struct buf good[3], t[3], o[2];
static unsigned long seed = 1;
/* 固定種子的亂數，結果可重現 / seeded random numbers, so that runs repeat */
static unsigned rnd(void) { seed = seed * 1103515245UL + 12345; return (unsigned)(seed >> 16) & 0x7FFF; }

/* 讀完整個檔案 / read a whole file */
static struct buf slurp(FILE *f)
{
    struct buf b = { 0, 0 };
    size_t k;
    do { b.p = realloc(b.p, b.n + 65536); k = fread(b.p + b.n, 1, 65536, f); b.n += (dime_u32)k; } while (k);
    return b;
}
/* read 回呼：核心要求讀表格以外的範圍就中止 / read callback; aborts if asked to read outside the table */
static int rd(void *u, dime_u32 off, void *d, dime_u16 n)
{
    struct buf *b = u;
    if (off > b->n || n > b->n - off || n > 64) { puts("read outside the table"); abort(); }
    memcpy(d, b->p + off, n);
    return 1;
}
/* 輸出累積在緩衝區 / collect the output */
static void out(void *u, const dime_u8 *p, dime_u16 n)
{
    struct buf *b = u;
    if (n > 12) abort();
    b->p = realloc(b->p, b->n + n + 1); memcpy(b->p + b->n, p, n); b->n += n;
}
/* 轉換一次，輸入切成 chunk 位元組一段 / one conversion, with the input cut into pieces of chunk bytes */
static void run(struct buf *in, struct buf *dst, int from, int to, int chunk, unsigned long *cnt)
{
    static dime_conv c;
    dime_cv_table tb[3];
    dime_u32 i, n;
    int k, ok[3];
    for (k = 0; k < 3; k++) ok[k] = dime_cv_open(&tb[k], rd, &t[k], t[k].n) == 0;
    dst->n = 0; cnt[0] = cnt[1] = cnt[2] = 0;
    memset(&c, 0xA5, sizeof c);
    if (dime_conv_init(&c, (dime_u8)from, ok[0] ? &tb[0] : 0, (dime_u8)to, ok[0] ? &tb[0] : 0, out, dst)) return;
    c.flags = DIME_CV_NCR;
    for (k = 1; k < 3; k++) if (ok[k]) dime_conv_script(&c, &tb[k]);
    for (i = 0; i < in->n; i += n) {
        n = chunk ? (dime_u32)chunk : 1 + rnd() % 9;
        if (n > in->n - i) n = in->n - i;
        dime_conv_write(&c, in->p + i, (dime_u16)n);
    }
    dime_conv_end(&c);
    cnt[0] = c.chars; cnt[1] = c.bad; cnt[2] = c.lost;
}

/* 亂切輸入、弄壞表格，都不能當掉或越界 / random cuts and damaged tables must neither crash nor read out of bounds */
int main(int argc, char **argv)
{
    struct buf text, in;
    unsigned long a[3], b[3];
    long r, rounds = argc > 1 ? atol(argv[1]) : 0;
    int k;
    if (argc != 5) return 2;
    for (k = 0; k < 3; k++) {
        FILE *f = fopen(argv[k + 2], "rb");
        if (!f) { perror(argv[k + 2]); return 2; }
        good[k] = slurp(f); fclose(f);
        t[k].p = malloc(good[k].n);
    }
    text = slurp(stdin);
    in.p = malloc(4096);
    for (r = 0; r < rounds; r++) {
        int from = (int)(rnd() % 4), to = (int)(rnd() % 4), hits = r % 4 ? (int)(rnd() % 60) : 0;
        dime_u32 i;
        for (k = 0; k < 3; k++) {
            t[k].n = good[k].n; memcpy(t[k].p, good[k].p, good[k].n);
        }
        while (hits--) {
            k = (int)(rnd() % 3);
            i = rnd() % 5 ? ((dime_u32)rnd() << 15 | rnd()) % t[k].n : 12 + rnd() % 44;  /* 偶爾改檔頭 / sometimes the header */
            t[k].p[i] = (unsigned char)(rnd() % 3 ? rnd() : 0xFF);
        }
        in.n = 1 + rnd() % 1500;
        i = text.n > in.n ? ((dime_u32)rnd() << 15 | rnd()) % (text.n - in.n) : 0;
        if (in.n > text.n) in.n = text.n;
        memcpy(in.p, text.p + i, in.n);
        if (from != DIME_CV_UTF8 || r % 3 == 0) for (i = 0; i < in.n; i++) if (from != DIME_CV_UTF8 || rnd() % 20 == 0) in.p[i] = (unsigned char)rnd();
        run(&in, &o[0], from, to, 0, a);
        run(&in, &o[1], from, to, 4096, b);
        if (o[0].n != o[1].n || (o[0].n && memcmp(o[0].p, o[1].p, o[0].n)) || memcmp(a, b, sizeof a)) {
            printf("round %ld: the result depends on the chunk size\n", r); return 1;
        }
    }
    printf("%ld rounds ok\n", rounds);
    return 0;
}
