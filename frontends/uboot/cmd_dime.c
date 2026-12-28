// SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
/* ==========================================================================
 * cmd_dime.c - DIME 的 U-Boot 前端：dime 指令與 "dime" stdio 輸入裝置
 *              U-Boot frontend of DIME: the dime command and stdio device
 *
 *   load mmc 0:1 0x82000000 PHRASE.DTB      （任何載入指令都可以；記憶體要保留著）
 *   dime attach 0x82000000                  掛上字表（直接用那塊記憶體，不複製）
 *   dime on [serial]                        把 stdin 換成 dime（包住原本的輸入裝置）
 *   dime off                                換回原本的輸入裝置
 *   dime usrload <addr> <size> / dime usrsave <addr>   學習表（usrsave 會設定 filesize）
 *   dime rows <n>                           終端機列數（組字列畫在最後一列，預設 24）
 *   dime cols <n>                           終端機欄數（右端標記用，預設 80）
 *   dime layout std|eten26|hsu              注音鍵盤排列（先 attach）
 *   dime mark on|ascii|off                  組字列右端顯示【祐】（ascii：[祐]；終端機要能顯示 UTF-8 漢字）
 *   dime status
 * 主控台是位元組串流：送出的字是 UTF-8，組字列用 ANSI 控制碼畫在最後一列。
 * The console is a byte stream: committed text is UTF-8 and the IME line is
 * drawn with ANSI escapes on the last row.
 * ========================================================================== */
#include <command.h>
#include <console.h>
#include <env.h>
#include <malloc.h>
#include <mapmem.h>
#include <stdio.h>
#include <stdio_dev.h>
#include <time.h>
#include <vsprintf.h>
#include <u-boot/schedule.h>
#include <linux/string.h>
#include "dime.h"
#include "doskey.h"
#include "efikey.h"
#include "termkey.h"

#define NTAB DIME_MAX_TABLES

static struct {
    dime_env env;
    dime_ctx *ctx;
    dos_ime dos;
    const u8 *tab[NTAB];
    ulong size[NTAB];
    int ntab;
    struct stdio_dev dev, *in;
    char oldin[80];                 /* 開啟前的 stdin，可能有好幾個裝置 / stdin before us, maybe several devices */
    int registered, rows, cols;
    u8 out[512];                    /* 給 CLI 的位元組 / bytes for the CLI */
    int oh, ot;
    termkey tk;
    ulong esc_at;
} D = { .rows = 24, .cols = 80 };

#ifdef DIME_UBOOT_TEST
/* 測試紀錄：每個鍵的原始位元組、之後的組字列、送出的內容 / test log: raw bytes of each key, the bar after it, the output */
static char tlog[1 << 16];
static int tlogn;
static u32 tout[4096];
static int toutn;
static void tl_puts(const char *s) { while (*s && tlogn + 1 < (int)sizeof tlog) tlog[tlogn++] = *s++; }
static void tl_hex(unsigned v, int d) { while (d--) { char c[2] = { "0123456789ABCDEF"[(v >> (4 * d)) & 15], 0 }; tl_puts(c); } }
static void tl_utf8(u32 c)
{
    char b[5] = { 0 };
    if (c < 0x80) b[0] = c;
    else if (c < 0x800) { b[0] = 0xC0 | c >> 6; b[1] = 0x80 | (c & 63); }
    else if (c < 0x10000) { b[0] = 0xE0 | c >> 12; b[1] = 0x80 | ((c >> 6) & 63); b[2] = 0x80 | (c & 63); }
    else { b[0] = 0xF0 | c >> 18; b[1] = 0x80 | ((c >> 12) & 63); b[2] = 0x80 | ((c >> 6) & 63); b[3] = 0x80 | (c & 63); }
    tl_puts(b);
}
#endif

/* 核心的 read 回呼：字表已在記憶體 / the core's read callback; tables are in memory */
static int t_read(void *user, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    if (t >= NTAB || !D.tab[t] || (ulong)off + len > D.size[t])
        return -1;
    memcpy(dst, D.tab[t] + off, len);
    return 0;
}

/* 輸出佇列（環狀），滿了就丟 / output ring buffer, dropping when full */
static void out_byte(u8 b)
{
    int t = (D.ot + 1) % sizeof D.out;
    if (t != D.oh) { D.out[D.ot] = b; D.ot = t; }
}

static void out_utf8(dime_char32 c)
{
    if (c < 0x80) out_byte(c);
    else if (c < 0x800) { out_byte(0xC0 | c >> 6); out_byte(0x80 | (c & 63)); }
    else if (c < 0x10000) { out_byte(0xE0 | c >> 12); out_byte(0x80 | ((c >> 6) & 63)); out_byte(0x80 | (c & 63)); }
    else { out_byte(0xF0 | c >> 18); out_byte(0x80 | ((c >> 12) & 63)); out_byte(0x80 | ((c >> 6) & 63)); out_byte(0x80 | (c & 63)); }
}

/* DTRE 主控台（frontends/uboot of DTRE）有自己的輸入法列；沒有裝或沒有開時回傳負值
   the DTRE console has its own line for us; negative when it is absent or off */
__weak int dtre_uboot_bar(const u32 *text, const u8 *attr, int n, const u32 *mark, int mark_n,
                          u8 mark_attr, u8 fill)
{
    return -1;
}

/* 組字列的 ANSI 控制碼：DTRE 已經在螢幕上畫好時，只送給序列埠
   ANSI text for the IME line: only to the serial port once DTRE has drawn it on the screen */
static void bar_puts(const char *s, int drawn)
{
    const char *out = env_get("stdout");
    struct stdio_dev *ser;
    if (!drawn) { puts(s); return; }
    ser = out && strstr(out, "serial") ? stdio_get_by_name("serial") : NULL;
    if (ser && ser->puts) ser->puts(ser, s);
}

/* 組字列：存游標、到最後一列、畫、清到行尾、還原 / the IME line */
static void draw_bar(void)
{
    static dime_char32 cells[DOS_BARCELLS];
    static dime_u8 attr[DOS_BARCELLS];
    char buf[DOS_BARCELLS * 8 + 64], *p = buf;
    const dime_char32 *mark = NULL;
    int n = dos_bar(&D.dos, cells, attr), k, cur = -1;
    int mn = D.dos.markcells ? dos_ime_mark(&D.dos, &mark) : 0;
    int drawn = !dtre_uboot_bar((const u32 *)cells, attr, n, (const u32 *)mark, mn, DOS_A_NUM, DOS_A_BAR);
    p += sprintf(p, "\0337\033[%d;1H", D.rows);
    for (k = 0; k < n; k++) {
        u32 c = cells[k];
        if (attr[k] != cur) {
            cur = attr[k];
            p += sprintf(p, cur == DOS_A_CUR ? "\033[0;1;37;46m" : cur == DOS_A_NUM ? "\033[0;1;33;44m"
                                                                 : "\033[0;1;37;44m");
        }
        if (c < 0x80) *p++ = c;
        else if (c < 0x800) { *p++ = 0xC0 | c >> 6; *p++ = 0x80 | (c & 63); }
        else if (c < 0x10000) { *p++ = 0xE0 | c >> 12; *p++ = 0x80 | ((c >> 6) & 63); *p++ = 0x80 | (c & 63); }
        else { *p++ = 0xF0 | c >> 18; *p++ = 0x80 | ((c >> 12) & 63); *p++ = 0x80 | ((c >> 6) & 63); *p++ = 0x80 | (c & 63); }
    }
    p += sprintf(p, "\033[0;1;37;44m\033[K");
    if (mn) {                                       /* 右端標記：欄數 − 格數 − 1，不寫最後一格 / right-end mark */
        int i;
        p += sprintf(p, "\033[%d;%dH\033[0;1;33;44m", D.rows, D.cols - D.dos.markcells);
        for (i = 0; i < mn; i++) {
            u32 c = mark[i];
            if (c < 0x80) *p++ = (char)c;
            else { *p++ = 0xE0 | c >> 12; *p++ = 0x80 | ((c >> 6) & 63); *p++ = 0x80 | (c & 63); }
        }
    }
    p += sprintf(p, "\033[0m\0338");
    *p = 0;
    bar_puts(buf, drawn);
}

/* 一個完整的鍵：交給 dime，送出的字與沒用掉的鍵（原始位元組）放進輸出
   One complete key goes to dime; committed text and unused keys, as their raw bytes, go to the output */
static void process(const termkey_key *k)
{
    dime_u8 sh;
    dime_u16 ax = efi_to_bios(k->scan, k->uc, k->shift, &sh);
    dime_u16 r = ax ? dos_key(&D.dos, ax, sh) : 0, n, j;
    dime_char32 buf[16];
#ifdef DIME_UBOOT_TEST
    tl_puts("R ");
    for (j = 0; j < D.tk.n; j++) tl_hex(D.tk.buf[j], 2);
    tl_puts("\n");
#endif
    while ((n = dime_take_commit(D.ctx, buf, 16)) != 0)
        for (j = 0; j < n; j++) {
            out_utf8(buf[j]);
#ifdef DIME_UBOOT_TEST
            if (toutn < 4096) tout[toutn++] = buf[j];
#endif
        }
    if (!(r & DIME_R_CONSUMED))
        for (j = 0; j < D.tk.n; j++) {
            out_byte(D.tk.buf[j]);
#ifdef DIME_UBOOT_TEST
            if (toutn < 4096) tout[toutn++] = D.tk.buf[j];
#endif
        }
    draw_bar();
#ifdef DIME_UBOOT_TEST
    {
        dime_char32 cells[DOS_BARCELLS];
        int bn = dos_bar(&D.dos, cells, 0), i;
        tl_puts("B ");
        for (i = 0; i < bn; i++) tl_utf8(cells[i]);
        tl_puts("\n");
    }
#endif
}

/* stdio 裝置：有沒有字可讀。順便處理下層裝置來的位元組 / stdio device: is input ready?  Also processes bytes from the device underneath */
static int dime_tstc(struct stdio_dev *dev)
{
    termkey_key k;
    while (D.oh == D.ot && D.in->tstc(D.in)) {
        if (termkey_feed(&D.tk, (u8)D.in->getc(D.in), &k) == TK_KEY) process(&k);
        else D.esc_at = get_timer(0);
    }
    if (D.oh == D.ot && termkey_pending(&D.tk) && get_timer(D.esc_at) > 30 &&
        termkey_flush(&D.tk, &k) == TK_KEY)             /* 單獨的 Esc 等 / lone Esc */
        process(&k);
    return D.oh != D.ot;
}

/* stdio 裝置：等到有字為止 / stdio device: wait for a byte */
static int dime_getc(struct stdio_dev *dev)
{
    u8 b;
    while (!dime_tstc(dev))
        schedule();
    b = D.out[D.oh];
    D.oh = (D.oh + 1) % sizeof D.out;
    return b;
}

/* 第一次用到時才建立核心 / create the core context on first use */
static int need_ctx(void)
{
    void *mem;
    if (D.ctx) return 0;
    D.env.read = t_read;
    mem = malloc(dime_ctx_size());
    if (!mem) { printf("dime: out of memory\n"); return -1; }
    D.ctx = dime_init(mem, dime_ctx_size(), &D.env);
    if (!D.ctx) return -1;
    dos_ime_init(&D.dos, D.ctx);        /* layout、mark 在 dime on 之前就能設 / settings work before "dime on" */
    return 0;
}

/* dime 指令：attach、on、off 等子命令 / the dime command: attach, on, off and so on */
static int do_dime(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
    if (argc < 2)
        return CMD_RET_USAGE;
    if (!strcmp(argv[1], "attach") && argc >= 3) {
        ulong addr = hextoul(argv[2], NULL), size;
        const u8 *h = map_sysmem(addr, 64);
        int r;
        if (need_ctx()) return CMD_RET_FAILURE;
        if (memcmp(h, "DIME", 4) || D.ntab >= NTAB) { printf("dime: not a DIME table\n"); return CMD_RET_FAILURE; }
        size = h[6] ? (ulong)h[8] << 24 | h[9] << 16 | h[10] << 8 | h[11]
                    : (ulong)h[11] << 24 | h[10] << 16 | h[9] << 8 | h[8];
        D.tab[D.ntab] = map_sysmem(addr, size);
        D.size[D.ntab] = size;
        r = dime_attach(D.ctx, D.ntab);
        if (r < 0) { D.tab[D.ntab] = NULL; printf("dime: attach failed (%d)\n", r); return CMD_RET_FAILURE; }
        D.ntab++;
        printf("dime: table %d attached (engine %d, %lu bytes)\n", D.ntab - 1, r, size);
        return 0;
    }
    if (!strcmp(argv[1], "on")) {
        const char *name = argc >= 3 ? argv[2] : "serial";
        if (!D.ctx || !dime_engine_count(D.ctx)) { printf("dime: attach a table first\n"); return CMD_RET_FAILURE; }
        D.in = stdio_get_by_name(name);
        if (!D.in || !D.in->getc) { printf("dime: no input device %s\n", name); return CMD_RET_FAILURE; }
        {
            const char *old = env_get("stdin");
            if (!old) strlcpy(D.oldin, name, sizeof D.oldin);
            else if (strcmp(old, "dime")) strlcpy(D.oldin, old, sizeof D.oldin);
        }
        if (!D.registered) {
            memset(&D.dev, 0, sizeof D.dev);
            strcpy(D.dev.name, "dime");
            D.dev.flags = DEV_FLAGS_INPUT;
            D.dev.getc = dime_getc;
            D.dev.tstc = dime_tstc;
            if (stdio_register(&D.dev)) return CMD_RET_FAILURE;
            termkey_init(&D.tk);
            D.registered = 1;
        }
        /* 經由環境變數切換：stdin 的回呼才會真的改主控台（CONSOLE_MUX 也一樣）
           switch through the environment so that the console callback applies it */
        if (env_set("stdin", "dime")) return CMD_RET_FAILURE;
        draw_bar();
        printf("dime: on (Ctrl+Space or F12: Chinese/English, Ctrl+Shift+Space or F11: next input method)\n");
        return 0;
    }
    if (!strcmp(argv[1], "off")) {
        if (D.oldin[0]) env_set("stdin", D.oldin);
        {
            char clr[32];
            sprintf(clr, "\0337\033[%d;1H\033[K\0338", D.rows);
            bar_puts(clr, !dtre_uboot_bar(NULL, NULL, 0, NULL, 0, 0, 0));
        }
        return 0;
    }
    if (!strcmp(argv[1], "rows") && argc >= 3) { D.rows = simple_strtoul(argv[2], NULL, 10); return 0; }
    if (!strcmp(argv[1], "cols") && argc >= 3) { D.cols = simple_strtoul(argv[2], NULL, 10); return 0; }
    if (!strcmp(argv[1], "layout") && argc >= 3) {
        static const char *const lays[] = { "std", "eten26", "hsu" };   /* DIME_BPMF_* */
        int i;
        if (!D.ctx) { printf("dime: attach a table first\n"); return CMD_RET_FAILURE; }
        for (i = 0; i < 3 && strcmp(argv[2], lays[i]); i++) { }
        if (i == 3) return CMD_RET_USAGE;
        dos_ime_set_layout(&D.dos, i);
        if (D.registered) draw_bar();
        return 0;
    }
    if (!strcmp(argv[1], "mark") && argc >= 3) {
        dos_ime_set_mark(&D.dos, !strcmp(argv[2], "on") ? 1 : !strcmp(argv[2], "ascii") ? 2 : 0, NULL, NULL);   /* 終端機顯示什麼由使用者負責 / the terminal is the user's business */
        if (D.registered) draw_bar();
        return 0;
    }
    if (!strcmp(argv[1], "usrsave") && argc >= 3) {
        ulong addr = hextoul(argv[2], NULL), n;
        u8 *p;
        if (!D.ctx) return CMD_RET_FAILURE;
        n = dime_userdict_bytes(D.ctx);
        p = map_sysmem(addr, n);
        dime_userdict_read(D.ctx, 0, p, n);
        env_set_hex("filesize", n);
        printf("dime: %lu bytes of learned phrases at %lx\n", n, addr);
        return 0;
    }
    if (!strcmp(argv[1], "usrload") && argc >= 4) {
        ulong addr = hextoul(argv[2], NULL), n = hextoul(argv[3], NULL), off;
        const u8 *p = map_sysmem(addr, n);
        if (!D.ctx) return CMD_RET_FAILURE;
        for (off = 0; off < n; off += 4096)
            dime_userdict_write(D.ctx, off, p + off, n - off > 4096 ? 4096 : n - off);
        return dime_userdict_end(D.ctx) ? CMD_RET_FAILURE : 0;
    }
    if (!strcmp(argv[1], "status")) {
        printf("dime: %d tables, %d engines, %lu bytes used\n", D.ntab, D.ctx ? dime_engine_count(D.ctx) : 0,
               D.ctx ? (ulong)dime_mem_used(D.ctx) : 0UL);
        return 0;
    }
#ifdef DIME_UBOOT_TEST
    if (!strcmp(argv[1], "log") && argc >= 3) {   /* 測試紀錄寫到記憶體 / dump the test log */
        ulong addr = hextoul(argv[2], NULL);
        int i;
        tl_puts("OUT ");
        for (i = 0; i < toutn; i++) tl_utf8(tout[i]);
        tl_puts("\n");
        memcpy(map_sysmem(addr, tlogn), tlog, tlogn);
        env_set_hex("filesize", tlogn);
        return 0;
    }
#endif
    return CMD_RET_USAGE;
}

U_BOOT_CMD(dime, 4, 0, do_dime, "DIME input method",
           "attach <addr>        - attach a DIME table loaded at <addr>\n"
           "dime on [indev]           - use the input method on stdin (wraps indev, default serial)\n"
           "dime off                  - back to the plain input device\n"
           "dime usrload <addr> <size> / usrsave <addr> - learned phrases\n"
           "dime rows <n>             - terminal rows (IME line on the last row)\n"
           "dime cols <n>             - terminal columns (for the right-end mark)\n"
           "dime layout std|eten26|hsu - Bopomofo keyboard layout\n"
           "dime mark on|ascii|off    - show the right-end mark (full-width or ASCII brackets)\n"
           "dime status");
