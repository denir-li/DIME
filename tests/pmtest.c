/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * pmtest.c - PalmOS 前端（pmcore.c + epglue.c）的 host 測試 / host test
 *
 *   pmtest [--uni] --cp CODEPAGE.PDB TABLE.PDB ... < keys
 *
 * 字表是 tools/dtb2pdb.py 產生的 Palm OS 資料庫（.PDB），用 pm_read 透過「記錄」讀取，
 * 和裝置上一樣會跨記錄邊界。按鍵從 BIOS 形式（K ax sh）轉成 keyDownEvent 的欄位，
 * 經過 pm_key、ep_key（bar 模式），送出的字和沒被用掉的字元進記事本（pm_pad）。
 * 每個鍵後印出 BAR <底部列>；結束時印出 OUT <送出的單位 + 沒被用掉的鍵，十六進位>
 * （規則同 dimehost，和 epcheck 比對方式相同）與 PAD <記事本的位元組，十六進位>。
 * 可以用 qemu-m68k 執行 m68k 版（大端序）。
 *
 * Tables are Palm OS databases made by tools/dtb2pdb.py and read by record through pm_read, so reads cross record
 * boundaries as on a device.  Keys in BIOS form become the fields of a keyDownEvent and pass pm_key and ep_key in bar
 * mode; committed text and unused characters go to the pad (pm_pad).  Prints BAR after each key, then OUT and PAD in
 * hex at the end.  Also runs as a big-endian m68k binary under qemu.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pmcore.h"

#define NT 9
static unsigned char *file[NT]; static unsigned long fsz[NT];
static pm_db db[NT];

/* 讀大端序數字（PDB 格式） / read a big-endian number, as in a PDB */
static unsigned long be(const unsigned char *p, int n)
{
    unsigned long v = 0;
    while (n--) v = v << 8 | *p++;
    return v;
}

/* PDB 檔裡第 rec 筆記錄 / record rec of a PDB file (what DmQueryRecord gives) */
static const unsigned char *record(int t, unsigned rec, unsigned long *len)
{
    unsigned n = (unsigned)be(file[t] + 76, 2);
    unsigned long o = be(file[t] + 78 + 8 * rec, 4);
    unsigned long e = rec + 1 < n ? be(file[t] + 78 + 8 * (rec + 1), 4) : fsz[t];
    *len = e - o;
    return file[t] + o;
}

/* 從 PDB 檔的某筆記錄讀資料 / read from a record of the PDB file */
static int get(void *u, dime_u16 t, dime_u16 rec, dime_u16 off, dime_u16 len, void *dst)
{
    unsigned long rl;
    const unsigned char *r;
    (void)u;
    if (t >= NT || !file[t] || rec >= db[t].nrec) return -1;
    r = record(t, rec, &rl);
    if ((unsigned long)off + len > rl) return -1;
    memcpy(dst, r + off, len);
    return 0;
}

/* 核心的 read 回呼 / the core's read callback */
static int rd(void *u, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    if (t >= NT || !file[t]) return -1;
    return pm_read(&db[t], get, u, t, off, len, dst);
}

static ep_ime E;
/* 核心的 can_output 回呼 / the core's can_output callback */
static dime_bool can_out(void *u, dime_char32 c) { (void)u; return ep_can_output(&E, c); }
static dime_u16 out[1 << 15]; static size_t outn;
static dime_u16 padbuf[1 << 15];
static pm_pad pad;
static int errors;

/* 送出的文字放進模擬的記事本 / put committed text in the simulated pad */
static void on_event(void *user, const ep_event *e)
{
    (void)user;
    if (e->op != EP_CHANGED) return;
    if (!e->confirmed) { fprintf(stderr, "preedit in bar mode\n"); errors++; return; }
    memcpy(out + outn, e->text, (size_t)e->len * 2); outn += (size_t)e->len;
    pm_pad_insert(&pad, e->text, e->len);
}

/* 讀一個 PDB 並檢查記錄大小 / load a PDB and check its record sizes */
static int load(const char *p, int t)
{
    FILE *f = fopen(p, "rb");
    unsigned long l0, ll;
    unsigned n;
    if (!f) return -1;
    fseek(f, 0, SEEK_END); fsz[t] = (unsigned long)ftell(f); fseek(f, 0, SEEK_SET);
    file[t] = malloc(fsz[t]);
    if (fread(file[t], 1, fsz[t], f) != fsz[t]) return -1;
    fclose(f);
    if (fsz[t] < 80 || file[t][60] != 'D' || memcmp(file[t] + 64, "DIME", 4)) return -1;
    n = (unsigned)be(file[t] + 76, 2);
    record(t, 0, &l0);
    record(t, n - 1, &ll);
    return pm_db_setup(&db[t], (dime_u16)n, (dime_u16)l0, (dime_u16)ll);
}

/* BIOS 形式 -> keyDownEvent（chr、modifiers）；Palm 沒有的鍵回傳 0 */
static int palm_event(unsigned ax, unsigned sh, unsigned *chr, unsigned *mods)
{
    unsigned al = ax & 0xFF, ah = ax >> 8;
    *mods = 0;
    if (sh & 3) *mods |= PM_SHIFT;
    if (sh & 4) *mods |= PM_CONTROL;
    if (sh & 8) *mods |= PM_OPTION;
    if (ax == 0x1C0D) { *chr = 0x0A; return 1; }
    if (al == 0 || al == 0xE0) {
        if (ah >= 0x78 && ah <= 0x81) { *chr = '0' + (ah - 0x77) % 10; return 1; }
        switch (ah) {
        case 0x48: *chr = 0x1E; return 1; case 0x50: *chr = 0x1F; return 1;
        case 0x4B: *chr = 0x1C; return 1; case 0x4D: *chr = 0x1D; return 1;
        case 0x53: *chr = 0x7F; return 1;
        case 0x49: *chr = 0x0B; *mods |= PM_COMMAND; return 1;
        case 0x51: *chr = 0x0C; *mods |= PM_COMMAND; return 1;
        }
        return 0;
    }
    *chr = al;
    return 1;
}

/* 從 stdin 讀按鍵，印出底部列與最後的文字 / read keys from stdin, print the bar and the final text */
int main(int argc, char **argv)
{
    static dime_env env;
    dime_ctx *ctx;
    char line[256];
    static char bytes[60000];
    int i, nt = 0, cp = -1, uni = 0;
    dime_u16 nb;
    env.read = rd;
    env.can_output = can_out;
    ctx = dime_init(malloc(dime_ctx_size()), dime_ctx_size(), &env);
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--uni")) { uni = 1; continue; }
        if (!strcmp(argv[i], "--cp") && i + 1 < argc) {
            if (load(argv[++i], NT - 1) < 0) { fprintf(stderr, "bad %s\n", argv[i]); return 1; }
            cp = NT - 1;
            continue;
        }
        if (nt >= NT - 1 || load(argv[i], nt) < 0 || dime_attach(ctx, (dime_u16)nt) < 0) {
            fprintf(stderr, "attach %s failed\n", argv[i]); return 1;
        }
        nt++;
    }
    ep_init(&E, ctx, 0, on_event, 0);
    if (!uni && (cp < 0 || ep_set_encoder(&E, rd, 0, (dime_u16)cp) < 0)) { fprintf(stderr, "need --cp\n"); return 1; }
    pad.u = padbuf; pad.max = sizeof padbuf / 2; pad.narrow = (dime_u8)!uni;
    while (fgets(line, sizeof line, stdin)) {
        unsigned ax, sh, chr, pmods, mods, code;
        if (sscanf(line, "K %x %x", &ax, &sh) != 2) continue;
        if (!palm_event(ax, sh, &chr, &pmods)) { fprintf(stderr, "key %04X not on Palm\n", ax); return 2; }
        code = pm_key((dime_u16)chr, 0, (dime_u16)pmods, &mods);
        if (!ep_key(&E, code, mods)) {
            dime_u16 u = (dime_u16)chr;
            if (ax & 0xFF) out[outn++] = (dime_u16)(ax & 0xFF);
            if (code == EP_K_BKSP) pm_pad_backspace(&pad);           /* 記事本的編輯鍵 / an editing key of the pad */
            else if (code == EP_K_ENTER) { u = 0x0A; pm_pad_insert(&pad, &u, 1); }
            else if (chr >= 0x20 && chr < 0x7F && !(pmods & (PM_OPTION | PM_CONTROL))) pm_pad_insert(&pad, &u, 1);
        }
        {
            dime_char32 cells[DOS_BARCELLS];
            char o[4 * DOS_BARCELLS + 1];
            size_t on = 0;
            dime_u16 n = ep_bar(&E, cells, 0), k;
            for (k = 0; k < n; k++) {
                dime_char32 c = cells[k];
                if (c < 0x80) o[on++] = (char)c;
                else if (c < 0x800) { o[on++] = (char)(0xC0 | c >> 6); o[on++] = (char)(0x80 | (c & 63)); }
                else if (c < 0x10000UL) { o[on++] = (char)(0xE0 | c >> 12); o[on++] = (char)(0x80 | ((c >> 6) & 63));
                                          o[on++] = (char)(0x80 | (c & 63)); }
                else { o[on++] = (char)(0xF0 | c >> 18); o[on++] = (char)(0x80 | ((c >> 12) & 63));
                       o[on++] = (char)(0x80 | ((c >> 6) & 63)); o[on++] = (char)(0x80 | (c & 63)); }
            }
            while (on && o[on - 1] == ' ') on--;
            o[on] = 0;
            printf("BAR %s\n", o);
        }
    }
    printf("OUT ");
    for (i = 0; i < (int)outn; i++) printf("%04X", out[i]);
    printf("\nPAD ");
    nb = pm_pad_bytes(&pad, bytes, sizeof bytes);
    for (i = 0; i < nb; i++) printf("%02X", (unsigned char)bytes[i]);
    printf("\n");
    return errors ? 1 : 0;
}
