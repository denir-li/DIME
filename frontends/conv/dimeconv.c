/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dimeconv.c - 漢字轉碼的命令列工具（電腦與 DOS 共用一份原始碼）
 *              command-line text converter, one source for desktops and DOS
 *
 *   dimeconv [-f 編碼] [-t 編碼] [-c 轉換] [-x] [-b] [-m] [-d 表格目錄] [輸入 [輸出]]
 *   DIMECONV /F:BIG5 /T:UTF8 /C:T2S IN.TXT OUT.TXT                        （DOS）
 *
 * 只用 C 標準函式庫；DOS 版用 Open Watcom 的 large model，表格放在 64 KB 以上的 halloc 記憶體。
 * Standard C only.  The DOS build uses Open Watcom's large model and keeps tables in huge memory.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dime_conv.h"

#if defined(__WATCOMC__) && defined(__I86__)
#include <dos.h>
#include <fcntl.h>
#include <io.h>
#include <malloc.h>
#define ON_DOS 1
typedef unsigned char __huge *big;
#else
#define ON_DOS 0
typedef unsigned char *big;
#endif

#define NTAB 4
static dime_cv_table tab[NTAB];
static struct src {                     /* 表格放在哪裡 / where a table lives */
    big mem;                            /* 讀進記憶體的那一段，沒有就是 0 / the part in memory, or 0 */
    dime_u32 lo, hi;                    /* 那一段的範圍 / its range in the file */
    FILE *f;                            /* 記憶體不夠時直接讀檔 / used when memory is short */
} src[NTAB];
#define NBLK 16                         /* 讀檔時的快取 / cache for tables left on disk */
static unsigned char blk[NBLK][512];
static struct { struct src *s; dime_u32 no; unsigned len; } blkid[NBLK];
static int ondisk;
static int ntab;
static dime_conv cv;
static unsigned char ibuf[ON_DOS ? 8192 : 65536], obuf[ON_DOS ? 8192 : 65536];
static unsigned olen;
static FILE *fo;
static int werr;
static const char *dir;
static char progdir[260];

/* 顯示用法後結束 / print the usage and exit */
static void usage(void)
{
    fputs("dimeconv - convert text between encodings and Chinese/Japanese scripts\n"
          "usage: dimeconv [-f FROM] [-t TO] [-c CONV] [-x] [-b] [-m] [-d DIR] [IN [OUT]]\n"
          "  -f, -t  utf8 utf16 utf16be big5 gbk gb2312 sjis eucjp cp949 euckr hannom\n"
          "          (-t default utf8; without -f only UTF-8 and UTF-16 are recognised)\n", stderr);
    fputs("  -c      s2t t2s   simplified <-> traditional Chinese (Taiwan forms)\n"
          "          t2j j2t   traditional Chinese <-> Japanese shinjitai\n"
          "          s2j j2s   simplified Chinese <-> Japanese shinjitai\n", stderr);
    fputs("  -x      write characters the target lacks as &#x4E2D; instead of ?\n"
          "  -b      start UTF-8/UTF-16 output with a byte order mark\n"
          "  -m      leave the tables on disk: slow, but needs little memory\n"
          "  -d DIR  where the .DCT tables are (default: $DIMECONV, then next to the program)\n"
          "Exit code: 0 all converted, 1 something was lost, 2 error.\n", stderr);
#if ON_DOS
    fputs("DOS style works too: DIMECONV /F:BIG5 /T:UTF8 /C:T2S IN.TXT OUT.TXT\n", stderr);
#endif
    exit(2);
}

/* 錯誤訊息，結束碼 2 / error message, exit code 2 */
static void die(const char *a, const char *b)
{
    fprintf(stderr, "dimeconv: %s%s\n", a, b);
    exit(2);
}

/* ---- 表格 / tables ---- */

/* 經 512 位元組區塊快取從磁碟讀（-m，或記憶體不夠時）/ read from disk through a cache of 512-byte blocks */
static int rdblk(struct src *s, dime_u32 off, unsigned char *buf, unsigned n)
{
    while (n) {
        dime_u32 no = off >> 9;
        unsigned at = (unsigned)(off & 511), k = 512 - at, b = (unsigned)((no ^ (dime_u32)(s - src) * 5) % NBLK);
        if (blkid[b].s != s || blkid[b].no != no) {
            blkid[b].s = 0;
            if (fseek(s->f, (long)(no << 9), SEEK_SET)) return 0;
            blkid[b].len = (unsigned)fread(blk[b], 1, 512, s->f);
            blkid[b].s = s; blkid[b].no = no;
        }
        if (k > n) k = n;
        if (at + k > blkid[b].len) return 0;
        memcpy(buf, blk[b] + at, k);
        buf += k; off += k; n -= k;
    }
    return 1;
}

/* dime_cv_table 的 read 回呼：表格在記憶體就複製，否則走快取 / read callback: copy from memory, or go through the cache */
static int rdtab(void *user, dime_u32 off, void *buf, dime_u16 n)
{
    struct src *s = (struct src *)user;
    if (!s->mem) return rdblk(s, off, (unsigned char *)buf, n);
    if (off >= s->lo && n <= s->hi - off && off <= s->hi) {
#if ON_DOS
        /* 正規化成段：位移 < 16，讀 64 位元組不會跨段 / normalise so that a short read never wraps */
        unsigned long lin = ((unsigned long)FP_SEG(s->mem) << 4) + FP_OFF(s->mem) + (off - s->lo);
        _fmemcpy(buf, MK_FP((unsigned)(lin >> 4), (unsigned)(lin & 15)), n);
#else
        memcpy(buf, s->mem + (off - s->lo), n);
#endif
        return 1;
    }
    return 0;
}

/* 字碼表只讀用得到的方向 / of an encoding only the direction in use is loaded */
static const dime_cv_table *load(const char *name, int encode)
{
    char path[300];
    struct src *s = &src[ntab];
    dime_cv_table *t = &tab[ntab++];
    const dime_cv_trie *r;
    long size, k;
    if (strlen(dir) > 270) die("path too long: ", dir);
    sprintf(path, "%s%s%s.DCT", dir, *dir && !strchr("/\\:", dir[strlen(dir) - 1]) ? "/" : "", name);
    if (!(s->f = fopen(path, "rb"))) die("cannot open ", path);
    setbuf(s->f, 0);
    if (fseek(s->f, 0, SEEK_END) || (size = ftell(s->f)) <= 0) die("cannot read ", path);
    if (dime_cv_open(t, rdtab, s, (dime_u32)size)) die("damaged table ", path);
    s->lo = 0; s->hi = (dime_u32)size;
    if (t->kind == DIME_CVK_CHARSET) {
        r = encode ? &t->b : &t->a;
        s->lo = r->idx < r->pages ? r->idx : r->pages;
        s->hi = r->idx < r->pages ? r->pages + (dime_u32)r->npages * 64 * r->width : r->idx + (dime_u32)r->nidx * 2;
    }
    if (ondisk || s->hi <= s->lo) return t;
    size = (long)(s->hi - s->lo);
#if ON_DOS
    s->mem = (big)halloc(size, 1);
#else
    s->mem = (big)malloc((size_t)size);
#endif
    if (!s->mem) return t;                              /* 留在磁碟上，慢但可以用 / stays on disk: slow, but works */
    if (fseek(s->f, (long)s->lo, SEEK_SET)) die("cannot read ", path);
    for (k = 0; k < size; ) {
        unsigned n = (unsigned)(size - k < (long)sizeof ibuf ? size - k : (long)sizeof ibuf);
        if (fread(ibuf, 1, n, s->f) != n) die("cannot read ", path);
#if ON_DOS
        _fmemcpy(MK_FP(FP_SEG(s->mem) + (unsigned)(k >> 4), FP_OFF(s->mem)), ibuf, n);   /* k 是 16 的倍數 / a multiple of 16 */
#else
        memcpy(s->mem + k, ibuf, n);
#endif
        k += n;
    }
    fclose(s->f); s->f = 0;
    return t;
}

/* ---- 參數 / arguments ---- */

static int same(const char *a, const char *b)           /* 不分大小寫，略過 - 和 _ / ignores case, - and _ */
{
    for (;; a++, b++) {
        int x, y;
        while (*a == '-' || *a == '_') a++;
        x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a;
        y = *b;
        if (x != y) return 0;
        if (!x) return 1;
    }
}

static const struct { const char *name, *table; int enc; } encs[] = {
    { "utf8", 0, DIME_CV_UTF8 }, { "65001", 0, DIME_CV_UTF8 }, { "cp65001", 0, DIME_CV_UTF8 },
    { "utf16", 0, DIME_CV_UTF16LE }, { "utf16le", 0, DIME_CV_UTF16LE }, { "utf16be", 0, DIME_CV_UTF16BE },
    { "big5", "BIG5", 0 }, { "cp950", "BIG5", 0 }, { "950", "BIG5", 0 },
    { "gbk", "GBK", 0 }, { "cp936", "GBK", 0 }, { "936", "GBK", 0 }, { "gb2312", "GB2312", 0 }, { "euccn", "GB2312", 0 },
    { "sjis", "SJIS", 0 }, { "shiftjis", "SJIS", 0 }, { "cp932", "SJIS", 0 }, { "932", "SJIS", 0 }, { "eucjp", "EUCJP", 0 },
    { "cp949", "CP949", 0 }, { "949", "CP949", 0 }, { "uhc", "CP949", 0 }, { "euckr", "EUCKR", 0 }, { "ksc5601", "EUCKR", 0 },
    { "hannom", "HANNOM", 0 }, { "cp5773", "HANNOM", 0 }, { "5773", "HANNOM", 0 }
};

/* 編碼名稱 -> encs[] 的序號，不認得就結束 / encoding name to its index in encs[]; exits if unknown */
static int enc(const char *s)
{
    int i;
    for (i = 0; i < (int)(sizeof encs / sizeof encs[0]); i++) if (same(s, encs[i].name)) return i;
    die("unknown encoding ", s);
    return 0;
}

/* ---- 輸入輸出 / input and output ---- */

/* 輸出緩衝區 / output buffer */
static void flush(void)
{
    if (olen && fwrite(obuf, 1, olen, fo) != olen) werr = 1;
    olen = 0;
}

static void out(void *user, const dime_u8 *p, dime_u16 n)
{
    (void)user;
    if (olen + n > sizeof obuf) flush();
    while (n--) obuf[olen++] = *p++;
}

static int utf8_ok(const unsigned char *p, unsigned n)  /* 開頭這一段是不是 UTF-8 / does this look like UTF-8? */
{
    unsigned i = 0, k, need;
    while (i < n) {
        if (p[i] < 0x80) { i++; continue; }
        need = p[i] >= 0xC2 && p[i] < 0xE0 ? 1 : p[i] >= 0xE0 && p[i] < 0xF0 ? 2 : p[i] >= 0xF0 && p[i] < 0xF5 ? 3 : 0;
        if (!need) return 0;
        for (k = 1; k <= need; k++) {
            if (i + k == n) return n == sizeof ibuf;    /* 只有讀滿一整塊時才可能切在字中間 / cut only by the buffer */
            if ((p[i + k] & 0xC0) != 0x80) return 0;
        }
        i += need + 1;
    }
    return 1;
}

/* 解析參數、開表格、轉換；結束碼 0 全部轉好、1 有字遺失、2 錯誤 / options, tables, conversion; exit code 0 = all converted, 1 = something lost, 2 = error */
int main(int argc, char **argv)
{
    static const char *const conv[][3] = { { "s2t", "S2T", 0 }, { "t2s", "T2S", 0 }, { "t2j", "T2J", 0 }, { "j2t", "J2T", 0 },
                                           { "s2j", "S2T", "T2J" }, { "j2s", "J2T", "T2S" } };
    const char *in = 0, *outn = 0, *v;
    int i, k, from = -1, to = -1, c = -1, flags = 0, noopt = 0;
    const dime_cv_table *tf = 0, *tt = 0;
    FILE *fi = stdin;
    unsigned n;
    char *slash;

    dir = getenv("DIMECONV");
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        int opt = !noopt && a[0] == '-' && a[1];
#if ON_DOS
        if (!noopt && a[0] == '/') opt = 1;
#endif
        if (!opt) {
            if (!in) in = a; else if (!outn) outn = a; else usage();
            continue;
        }
        if (a[0] == '-' && a[1] == '-' && !a[2]) { noopt = 1; continue; }
        k = a[1] >= 'A' && a[1] <= 'Z' ? a[1] + 32 : a[1];
        if (strchr("xbm", k)) {
            if (a[2]) usage();
            if (k == 'm') ondisk = 1; else flags |= k == 'x' ? DIME_CV_NCR : DIME_CV_BOM;
        } else if (strchr("ftcd", k)) {
            v = a[2] ? a + 2 + (a[2] == ':' || a[2] == '=') : ++i < argc ? argv[i] : "";
            if (!*v) usage();
            if (k == 'f') from = enc(v);
            else if (k == 't') to = enc(v);
            else if (k == 'd') dir = v;
            else {
                for (c = 0; c < 6 && !same(v, conv[c][0]); c++) { }
                if (c == 6) die("unknown conversion ", v);
            }
        } else usage();
    }
    if (from < 0 && to < 0 && c < 0 && !flags) usage();
    if (!dir) {
        strncpy(progdir, argv[0], sizeof progdir - 1);
        slash = strrchr(progdir, '/');
        v = strrchr(progdir, '\\');
        if (v && (!slash || v > slash)) slash = progdir + (v - progdir);
        if (slash) slash[1] = 0; else progdir[0] = 0;
        dir = progdir;
    }
    if (in && !strcmp(in, "-")) in = 0;
    if (outn && !strcmp(outn, "-")) outn = 0;
    if (in && outn) {
#if ON_DOS
        if (!stricmp(in, outn)) die("input and output are the same file: ", in);
#else
        if (!strcmp(in, outn)) die("input and output are the same file: ", in);
#endif
    }

    if (c >= 0) for (k = 1; k < 3; k++) if (conv[c][k]) load(conv[c][k], 0);
    if (from >= 0 && encs[from].table) tf = load(encs[from].table, 0);
    if (to < 0) to = 0;
    if (encs[to].table) tt = load(encs[to].table, 1);

    if (in && !(fi = fopen(in, "rb"))) die("cannot open ", in);
#if ON_DOS
    if (!in) setmode(fileno(stdin), O_BINARY);
    if (!outn) setmode(fileno(stdout), O_BINARY);
#endif
    n = (unsigned)fread(ibuf, 1, sizeof ibuf, fi);
    if (from < 0) {                                     /* 只認 BOM 和 UTF-8，不猜 Big5 或 GB / never guesses legacy ones */
        if (n >= 2 && ibuf[0] == 0xFF && ibuf[1] == 0xFE) from = enc("utf16le");
        else if (n >= 2 && ibuf[0] == 0xFE && ibuf[1] == 0xFF) from = enc("utf16be");
        else if (utf8_ok(ibuf, n)) from = 0;
        else die("the input is not UTF-8; name its encoding with -f", "");
    }
    /* 確定輸入讀得到、參數都對，才建立輸出檔 / create the output only when everything else is in order */
    fo = outn ? fopen(outn, "wb") : stdout;
    if (!fo) die("cannot create ", outn);
    if (dime_conv_init(&cv, (dime_u8)encs[from].enc, tf, (dime_u8)encs[to].enc, tt, out, 0)) die("internal error", "");
    cv.flags = (dime_u8)flags;
    if (c >= 0) for (k = 0; k < 2 && conv[c][k + 1]; k++) dime_conv_script(&cv, &tab[k]);
    while (n) {
        dime_conv_write(&cv, ibuf, (dime_u16)(n > 32768U ? 32768U : n));
        if (n > 32768U) dime_conv_write(&cv, ibuf + 32768U * (sizeof ibuf > 32768U), (dime_u16)(n - 32768U));
        n = (unsigned)fread(ibuf, 1, sizeof ibuf, fi);
    }
    if (ferror(fi)) die("read error", "");
    dime_conv_end(&cv);
    flush();
    if (fflush(fo) || werr || (outn && fclose(fo))) die("write error (disk full?)", "");
    if (cv.bad) fprintf(stderr, "dimeconv: %lu undecodable sequences\n", (unsigned long)cv.bad);
    if (cv.lost) fprintf(stderr, "dimeconv: %lu characters not in the target encoding\n", (unsigned long)cv.lost);
    return cv.bad || cv.lost ? 1 : 0;
}
