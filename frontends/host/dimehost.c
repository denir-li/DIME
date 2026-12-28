/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dimehost.c - host 測試前端 / host test frontend
 *
 * 把字表檔讀進記憶體（這裡可以用 malloc：只有核心不行），從標準輸入讀 DOS 按鍵，
 * 經過 frontends/dos/doskey.c 送進 DIME，輸出 UTF-8：
 *   K <ax> <sh>      按鍵（十六進位），例如 K 1C0D 0
 *   B                印出第 26 列：BAR <內容>
 *   S <file>         學習表存檔；L <file> 讀檔
 * 結束時印出 OUT <程式收到的文字>（送出的字＋交給程式且 al != 0 的按鍵），
 * 和 tests/dosime 的 TK.COM 收到的內容相同格式。
 * Reads DOS key events from stdin, feeds them through the DOS key mapping
 * into DIME and prints what the program would receive.
 *
 *   dimehost PHRASE.DTB [ASSOC.DTB] < keys.txt
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dime.h"
#include "doskey.h"
#include "efikey.h"
#include "termkey.h"
#include "grubkey.h"
#include "lpkey.h"

typedef struct { unsigned char *data; unsigned long size; } blob;
static blob tabs[DIME_MAX_TABLES];

/* 核心的 read 回呼：字表整個在記憶體 / the core's read callback; tables are held in memory */
static int rd(void *user, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    (void)user;
    if (t >= DIME_MAX_TABLES || !tabs[t].data || off + len > tabs[t].size) {
        /* 字表尾端以外補 0（DOSIME 的 XMS 也多配了一點）/ zero past the end */
        unsigned long have = (t < DIME_MAX_TABLES && off < tabs[t].size) ? tabs[t].size - off : 0;
        if (have > len) have = len;
        if (have) memcpy(dst, tabs[t].data + off, have);
        memset((char *)dst + have, 0, len - have);
        return have ? 0 : -1;
    }
    memcpy(dst, tabs[t].data + off, len);
    return 0;
}

/* --cp：輸出編碼表（dimec.py codepage），can_output 用它判斷 / encoder table */
static blob cpmap;
static unsigned long cp_n;
static int cp_big;

/* 讀 n 位元組的數字（依編碼表的位元組順序）/ read an n-byte number in the encoder table's byte order */
static unsigned long rdu(const unsigned char *p, int n)
{
    unsigned long v = 0;
    int k;
    for (k = 0; k < n; k++) v = cp_big ? (v << 8) | p[k] : v | ((unsigned long)p[k] << (8 * k));
    return v;
}

/* 有沒有輸出編碼：查編碼表；或只看是不是 BMP / deliverable? by encoder table, or simply inside the BMP */
static dime_bool can_out(void *user, dime_char32 c)
{
    unsigned long lo = 0, hi = cp_n;
    (void)user;
    if (c < 0x80) return 1;
    while (lo < hi) {
        unsigned long mid = (lo + hi) / 2, v = rdu(cpmap.data + 64 + 6 * mid, 4);
        if (v == c) return 1;
        if (v < c) lo = mid + 1; else hi = mid;
    }
    return 0;
}

static dime_bool can_bmp(void *user, dime_char32 c) { (void)user; return c < 0x10000; }

/* 整個檔案讀進記憶體，0 = 成功 / read a whole file, 0 = ok */
static int load(const char *path, blob *b)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    b->size = (unsigned long)ftell(f);
    fseek(f, 0, SEEK_SET);
    b->data = (unsigned char *)malloc(b->size);
    if (fread(b->data, 1, b->size, f) != b->size) { fclose(f); return -1; }
    fclose(f);
    return 0;
}

static char outtext[1 << 16];
static size_t outn;

/* 一個字以 UTF-8 接到 buf 後面 / append one character as UTF-8 */
static void utf8(char *buf, size_t *n, dime_char32 c)
{
    if (c < 0x80) buf[(*n)++] = (char)c;
    else if (c < 0x800) { buf[(*n)++] = (char)(0xC0 | c >> 6); buf[(*n)++] = (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) {
        buf[(*n)++] = (char)(0xE0 | c >> 12); buf[(*n)++] = (char)(0x80 | ((c >> 6) & 63));
        buf[(*n)++] = (char)(0x80 | (c & 63));
    } else {
        buf[(*n)++] = (char)(0xF0 | c >> 18); buf[(*n)++] = (char)(0x80 | ((c >> 12) & 63));
        buf[(*n)++] = (char)(0x80 | ((c >> 6) & 63)); buf[(*n)++] = (char)(0x80 | (c & 63));
    }
}

/* 記下程式收到的字 / record text the application receives */
static void emit(dime_char32 c)
{
    if (outn + 8 < sizeof outtext) utf8(outtext, &outn, c);
}

/* GO 之後列出送出的字的 UTF-8 位元組 / committed text as UTF-8 bytes */
static void print_bytes(dime_ctx *ctx)
{
    dime_char32 buf[16];
    dime_u16 n, k;
    printf("GO");
    while ((n = dime_take_commit(ctx, buf, 16)) != 0)
        for (k = 0; k < n; k++) {
            char o[8];
            size_t m = 0, j;
            utf8(o, &m, buf[k]);
            for (j = 0; j < m; j++) printf(" %x", (unsigned)(unsigned char)o[j]);
        }
}

/* 從 stdin 讀按鍵紀錄，每個鍵印出第 26 列，最後印出收到的文字，給差異測試用
   Reads recorded keys from stdin, prints row 26 after each and the delivered text at the end; used by the
   differential tests */
int main(int argc, char **argv)
{
    static dime_env env;
    static dos_ime dos;
    void *mem;
    dime_ctx *ctx;
    char line[512];
    int i;

    int nt = 0, noui = 0, asdf = 0, bpmflay = 0, mark = 0;
    if (argc < 2) {
        fprintf(stderr, "usage: dimehost [--cp CODEPAGE.DTB] [--nobig5ui] [--asdf] [--bpmf 0|1|2] [--mark|--mark2] TABLE.DTB ... < keys\n");
        return 2;
    }
    env.read = rd;
    mem = malloc(dime_ctx_size());
    ctx = dime_init(mem, dime_ctx_size(), &env);
    if (!ctx) { fprintf(stderr, "dime_init failed\n"); return 1; }
    for (i = 1; i < argc; i++) {
        int r;
        if (!strcmp(argv[i], "--cp") && i + 1 < argc) {
            if (load(argv[++i], &cpmap)) { fprintf(stderr, "cannot read %s\n", argv[i]); return 1; }
            cp_big = cpmap.data[6];
            cp_n = rdu(cpmap.data + 16, 4);
            env.can_output = can_out;
            continue;
        }
        if (!strcmp(argv[i], "--nobig5ui")) { noui = 1; continue; }
        if (!strcmp(argv[i], "--asdf")) { asdf = 1; continue; }
        if (!strcmp(argv[i], "--mark")) { mark = 1; continue; }
        if (!strcmp(argv[i], "--mark2")) { mark = 2; continue; }
        if (!strcmp(argv[i], "--bpmf") && i + 1 < argc) { bpmflay = atoi(argv[++i]); continue; }   /* 0 大千 1 倚天26 2 許氏 / Bopomofo layout */
        if (!strcmp(argv[i], "--bmp")) { env.can_output = can_bmp; continue; }
        if (nt >= DIME_MAX_TABLES || load(argv[i], &tabs[nt])) { fprintf(stderr, "cannot read %s\n", argv[i]); return 1; }
        r = dime_attach(ctx, (dime_u16)nt);
        if (r < 0) { fprintf(stderr, "dime_attach(%s) = %d\n", argv[i], r); return 1; }
        nt++;
    }
    dos_ime_init(&dos, ctx);
    if (noui) dos.big5ui = 0;
    if (asdf) dos_ime_set_asdf(&dos);
    dos_ime_set_layout(&dos, (dime_u8)bpmflay);
    dos_ime_set_mark(&dos, mark, env.can_output, env.user);
    fprintf(stderr, "ctx %lu bytes max, %lu used\n", (unsigned long)dime_ctx_size(),
            (unsigned long)dime_mem_used(ctx));

    while (fgets(line, sizeof line, stdin)) {
        unsigned ax, sh;
        char path[400];
        unsigned es, eu, esh;
        if (line[0] == 'R' && line[1] == ' ') {
            /* 序列終端機的原始位元組（U-Boot 前端的紀錄，一行一個鍵）：termkey -> efikey -> doskey；
               沒用掉的鍵把原始位元組當成字送出（和 cmd_dime.c 的測試紀錄同一個規則）
               Raw bytes from a serial terminal, one key a line, as logged by the U-Boot frontend; unused
               keys emit their bytes, the rule cmd_dime.c follows too */
            static termkey tk;
            termkey_key kk;
            const char *h = line + 2;
            int got = 0, hi;
            termkey_init(&tk);
            while (sscanf(h, "%2x", (unsigned *)&hi) == 1) {
                if (termkey_feed(&tk, (dime_u8)hi, &kk) == TK_KEY) got = 1;
                h += 2;
            }
            if (!got && termkey_flush(&tk, &kk) == TK_KEY) got = 1;
            if (got) {
                dime_u8 bsh;
                dime_u16 bax = efi_to_bios(kk.scan, kk.uc, kk.shift, &bsh);
                dime_u16 r = bax ? dos_key(&dos, bax, bsh) : 0, k, n;
                dime_char32 buf[DIME_COMMIT_MAX];
                while ((n = dime_take_commit(ctx, buf, DIME_COMMIT_MAX)) != 0)
                    for (k = 0; k < n; k++) emit(buf[k]);
                if (!(r & DIME_R_CONSUMED)) for (k = 0; k < tk.n; k++) emit(tk.buf[k]);
            }
        } else if (sscanf(line, "E %x %x %x", &es, &eu, &esh) == 3) {
            /* UEFI 原始按鍵（UEFIME 的紀錄）：經 efikey.c 轉換，沒用掉就送出原本的字
               Raw UEFI keys as logged by UEFIME, through efikey.c; unused keys emit their character */
            dime_u8 bsh;
            dime_u16 bax = efi_to_bios((dime_u16)es, (dime_u16)eu, (dime_u32)esh, &bsh);
            dime_u16 r = bax ? dos_key(&dos, bax, bsh) : 0;
            dime_char32 buf[DIME_COMMIT_MAX];
            dime_u16 n, k;
            while ((n = dime_take_commit(ctx, buf, DIME_COMMIT_MAX)) != 0)
                for (k = 0; k < n; k++) emit(buf[k]);
            if (!(r & DIME_R_CONSUMED) && eu) emit(eu);
        } else if (line[0] == 'N') {                /* 從英數模式開始（GRUB 前端）/ start in English mode */
            dos.chinese = 0;
        } else if (sscanf(line, "G %x %x", &es, &esh) == 2) {
            /* GRUB 按鍵（dime log 的紀錄）：印出交給 GRUB 的按鍵 / GRUB key: print what GRUB receives */
            dime_u8 bsh;
            dime_u16 bax = grub_to_bios((dime_u32)es, (dime_u32)esh, &bsh);
            dime_u16 r = bax ? dos_key(&dos, bax, bsh) : 0, k, n;
            dime_char32 buf[16];
            printf("GO");
            while ((n = dime_take_commit(ctx, buf, 16)) != 0)
                for (k = 0; k < n; k++) printf(" %lx", (unsigned long)buf[k]);
            if (!(r & DIME_R_CONSUMED)) printf(" %x", es);
            printf("\n");
        } else if (line[0] == 'L' && line[1] == 'K' && sscanf(line, "LK %x %x %x", &es, &eu, &esh) == 3) {
            /* libpayload 按鍵：值、修飾鍵、掃描碼；送出的字以 UTF-8 位元組列出 / libpayload key, output as bytes */
            dime_u8 bsh;
            dime_u16 bax = lp_to_bios((dime_u32)es, eu, esh, &bsh);
            dime_u16 r = bax ? dos_key(&dos, bax, bsh) : 0;
            print_bytes(ctx);
            if (!(r & DIME_R_CONSUMED) && es) printf(" %x", es);
            printf("\n");
        } else if (line[0] == 'L' && line[1] == 'U') {
            /* libpayload 的序列埠：一個鍵的原始位元組 / one serial key as raw bytes */
            static termkey tk;
            termkey_key kk;
            const char *h = line + 2;
            unsigned hi;
            int got = 0, used;
            termkey_init(&tk);
            while (sscanf(h, "%x%n", &hi, &used) == 1) { if (termkey_feed(&tk, (dime_u8)hi, &kk) == TK_KEY) got = 1; h += used; }
            if (got || termkey_flush(&tk, &kk) == TK_KEY) {
                dime_u8 bsh;
                dime_u16 bax = efi_to_bios(kk.scan, kk.uc, kk.shift, &bsh);
                dime_u16 r = bax ? dos_key(&dos, bax, bsh) : 0, k;
                print_bytes(ctx);
                if (!(r & DIME_R_CONSUMED)) for (k = 0; k < tk.n; k++) printf(" %x", (unsigned)tk.buf[k]);
            }
            printf("\n");
        } else if (sscanf(line, "K %x %x", &ax, &sh) == 2) {
            dime_u16 r = dos_key(&dos, (dime_u16)ax, (dime_u8)sh);
            dime_char32 buf[DIME_COMMIT_MAX];
            dime_u16 n, k;
            while ((n = dime_take_commit(ctx, buf, DIME_COMMIT_MAX)) != 0)
                for (k = 0; k < n; k++) emit(buf[k]);
            /* 交給程式的按鍵：al >= 80h 以 U+F700+al 標記（測試程式再還原成原始位元組）
               passed keys; al >= 80h is marked as U+F700+al for the test */
            if (!(r & DIME_R_CONSUMED) && (ax & 0xFF))
                emit((ax & 0x80) ? 0xF700u + (ax & 0xFF) : (ax & 0xFF));
        } else if (line[0] == 'B') {
            dime_char32 cells[DOS_BARCELLS];
            char o[4 * DOS_BARCELLS + 1];
            size_t on = 0;
            dime_u16 n = dos_bar(&dos, cells, 0), k;
            for (k = 0; k < n; k++) utf8(o, &on, cells[k]);
            while (on && o[on - 1] == ' ') on--;
            o[on] = 0;
            printf("BAR %s\n", o);
            {   const dime_char32 *m;                   /* 右端標記 / mark */
                dime_u8 mn = dos_ime_mark(&dos, &m), mk;
                dime_u16 cl = 0;
                for (k = 0; k < n; k++) cl += cells[k] < 0x80 ? 1 : 2;
                if (mn) {
                    on = 0;
                    for (mk = 0; mk < mn; mk++) utf8(o, &on, m[mk]);
                    o[on] = 0;
                    printf("MARK %s CELLS %u\n", o, cl);
                }
            }
        } else if (sscanf(line, "S %399s", path) == 1) {
            FILE *f = fopen(path, "wb");
            unsigned char b[100];
            dime_u32 off = 0;
            dime_u16 n;
            while ((n = dime_userdict_read(ctx, off, b, sizeof b)) != 0) { fwrite(b, 1, n, f); off += n; }
            fclose(f);
            printf("SAVED %lu\n", (unsigned long)off);
        } else if (sscanf(line, "L %399s", path) == 1) {
            FILE *f = fopen(path, "rb");
            unsigned char b[77];
            dime_u32 off = 0;
            size_t n;
            while ((n = fread(b, 1, sizeof b, f)) != 0) { dime_userdict_write(ctx, off, b, (dime_u16)n); off += n; }
            fclose(f);
            printf("LOADED %d\n", dime_userdict_end(ctx));
        }
    }
    outtext[outn] = 0;
    printf("OUT %s\n", outtext);
    return 0;
}
