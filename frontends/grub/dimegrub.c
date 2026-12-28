/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dimegrub.c - DIME 的 GRUB 2 前端：dime 指令與 "dime" 輸入終端機
 *              GRUB 2 frontend of DIME: the dime command and input terminal
 *
 *   insmod dime
 *   dime attach ($root)/dime/PHRASE.DTB     載入並掛上字表（可以一次寫好幾個檔）
 *   dime on                                 包住目前的輸入終端機；一開始是英數模式
 *   dime off                                換回原本的輸入終端機
 *   dime read VAR [提示]                    讀一行（可以有中文）放進環境變數
 *   dime layout std|eten26|hsu              注音鍵盤排列
 *   dime mark on|ascii|off                  組字列右端標記【祐】或 [祐]
 *   dime usrload FILE                       載入學習表
 *   dime status
 *
 * 運作方式 / how it works
 *   - GRUB 的按鍵是一個 int，可以直接放 Unicode 碼，所以送出的字就是一個「按鍵」。
 *   - 英數模式完全不畫東西：選單、選單編輯器看起來和沒有 dime 時一樣。
 *   - 中文模式的組字列只在等按鍵時出現，把按鍵交出去之前先擦掉，所以不會被捲進畫面。
 *     平常畫在最後一列；游標在最後一列附近時改畫在第一列。
 *   - A GRUB key is an int that can hold a code point, so committed text is
 *     delivered as keys.  Nothing is drawn in English mode; in Chinese mode the
 *     bar exists only while waiting for a key.
 *
 * GRUB 模組必須能以 GPLv3 散布。本檔採 Apache-2.0 OR BSD-2-Clause-Patent，兩者都和
 * GPLv3 相容；編譯出來的 dime.mod 連結了 GRUB，整體以 GPLv3+ 散布。
 * The sources are GPLv3-compatible; the built dime.mod links with GRUB and is
 * distributed under GPLv3+ as a whole.
 * ========================================================================== */
#include <grub/charset.h>
#include <grub/command.h>
#include <grub/dl.h>
#include <grub/env.h>
#include <grub/err.h>
#include <grub/file.h>
#include <grub/misc.h>
#include <grub/mm.h>
#include <grub/term.h>
#include <grub/time.h>
#include "dime.h"
#include "doskey.h"
#include "grubkey.h"

GRUB_MOD_LICENSE ("GPLv3+");

#define NTAB   DIME_MAX_TABLES
#define NUNDER 8                        /* 最多包住幾個輸入終端機 / wrapped terminals */
#define NOUT   8                        /* 最多幾個輸出終端機要記組字列 / outputs with a bar */
#define QMAX   256
#define LINEMAX 1024                    /* dime read 一行最多幾個字 / characters per line */

struct barpos { grub_term_output_t t; int row; };

static struct {
    dime_env env;
    dime_ctx *ctx;
    void *mem;
    dos_ime dos;
    grub_uint8_t *tab[NTAB];
    grub_size_t size[NTAB];
    int ntab, ime, on;                  /* ime：dos_ime 已初始化；on：dime 終端機已登記 */
    grub_term_input_t under[NUNDER];
    int nunder;
    int q[QMAX];                        /* 要交給 GRUB 的按鍵 / keys for GRUB */
    int qh, qt;
    struct barpos bar[NOUT];            /* 目前畫著的組字列 / bars on screen */
    int nbar, dirty;
    grub_uint8_t u8st;                  /* 序列埠 UTF-8 解碼 / serial UTF-8 decoder */
    dime_u32 u8acc;
} D;

#ifdef DIME_GRUB_TEST
/* 測試紀錄：每個鍵的原始值、之後的組字列、交給 GRUB 的字 / test log: raw value of each key, the bar after it, keys given to GRUB */
static dime_u32 *tlog;
static int tlogn;
#define TLOGMAX 65536
static void tl(dime_u32 v) { if (tlog && tlogn < TLOGMAX) tlog[tlogn++] = v; }
#endif

/* 核心的 read 回呼：字表在記憶體 / the core's read callback; tables are in memory */
static int t_read(void *user, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    (void) user;
    if (t >= NTAB || !D.tab[t] || off > D.size[t] || len > D.size[t] - off)
        return -1;
    grub_memcpy(dst, D.tab[t] + off, len);
    return 0;
}

/* ---------------- 按鍵佇列 / key queue ---------------- */

/* 交給 GRUB 的鍵先進環狀佇列 / ring buffer of keys for GRUB */
static void q_put(int k)
{
    int t = (D.qt + 1) % QMAX;
    if (t != D.qh) { D.q[D.qt] = k; D.qt = t; }
#ifdef DIME_GRUB_TEST
    tl('O'); tl((dime_u32) k);
#endif
}

static int q_get(void)
{
    int k = D.q[D.qh];
    D.qh = (D.qh + 1) % QMAX;
    return k;
}

/* ---------------- 組字列 / the IME bar ---------------- */

/* 這個輸出終端機還在使用嗎 / is this output terminal still active? */
static int out_active(grub_term_output_t t)
{
    grub_term_output_t o;
    FOR_ACTIVE_TERM_OUTPUTS(o) if (o == t) return 1;
    return 0;
}

/* 能不能顯示非 ASCII 字：BIOS 文字模式（CP437）和純 ASCII 終端機不行
   text consoles limited to CP437 or ASCII cannot show the characters */
static int out_unicode(grub_term_output_t t)
{
    grub_uint32_t ty = t->flags & GRUB_TERM_CODE_TYPE_MASK;
    return ty != GRUB_TERM_CODE_TYPE_ASCII && ty != GRUB_TERM_CODE_TYPE_CP437;
}

/* 一個字在這個終端機佔幾格 / cells a character takes on this terminal */
static int cwidth(grub_term_output_t t, dime_char32 c)
{
    struct grub_unicode_glyph g;
    grub_memset(&g, 0, sizeof g);
    g.base = c;
    g.estimated_width = c < 0x80 ? 1 : 2;
    return (int) grub_term_getcharwidth(t, &g);
}

/* 清掉之前畫的組字列並還原游標 / erase the lines drawn before and restore the cursor */
static void bar_erase(void)
{
    int i, k, w;
    for (i = 0; i < D.nbar; i++) {
        grub_term_output_t t = D.bar[i].t;
        struct grub_term_coordinate save;
        if (!out_active(t) || D.bar[i].row >= (int) grub_term_height(t)) continue;
        save = grub_term_getxy(t);
        grub_term_setcursor(t, 0);
        grub_term_gotoxy(t, (struct grub_term_coordinate) { 0, D.bar[i].row });
        w = (int) grub_term_width(t) - 1;
        for (k = 0; k < w; k++) grub_putcode(' ', t);
        grub_term_gotoxy(t, save);
        grub_term_setcursor(t, 1);
        grub_term_refresh(t);
    }
    D.nbar = 0;
}

/* 在每個能顯示 UTF-8 的終端機畫組字列 / draw the line on every terminal that shows UTF-8 */
static void bar_draw(void)
{
    static dime_char32 cells[DOS_BARCELLS];
    grub_term_output_t t;
    const dime_char32 *m;
    int n, mn;
    D.dirty = 0;
    bar_erase();
    if (!D.dos.chinese) return;
    n = dos_bar(&D.dos, cells, 0);
    mn = dos_ime_mark(&D.dos, &m);
    FOR_ACTIVE_TERM_OUTPUTS(t) {
        struct grub_term_coordinate save;
        int w = (int) grub_term_width(t) - 1, h = (int) grub_term_height(t);
        int x = 0, k, mw = 0, lim, row;         /* 不寫最後一格，免得捲動 / never the last column */
        if (D.nbar >= NOUT || (t->flags & GRUB_TERM_DUMB) || h < 3) continue;
        save = grub_term_getxy(t);
        row = (int) save.y >= h - 1 ? 0 : h - 1;
        for (k = 0; k < mn; k++) mw += cwidth(t, m[k]);
        if (mw + 20 > w) mw = 0;                /* 太窄就不放標記 / no room */
        lim = w - (mw ? mw + 1 : 0);
        grub_term_setcursor(t, 0);
        grub_term_setcolorstate(t, GRUB_TERM_COLOR_HIGHLIGHT);
        grub_term_gotoxy(t, (struct grub_term_coordinate) { 0, row });
        for (k = 0; k < n; k++) {
            int cw = cwidth(t, cells[k]);
            if (x + cw > lim) break;
            grub_putcode(cells[k], t);
            x += cw;
        }
        for (; x < w - mw; x++) grub_putcode(' ', t);
        if (mw) for (k = 0; k < mn; k++) grub_putcode(m[k], t);
        grub_term_setcolorstate(t, GRUB_TERM_COLOR_NORMAL);
        grub_term_gotoxy(t, save);
        grub_term_setcursor(t, 1);
        grub_term_refresh(t);
        D.bar[D.nbar].t = t;
        D.bar[D.nbar++].row = row;
    }
}

/* ---------------- 輸入終端機 / the input terminal ---------------- */

/* 包住的終端機可能隨模組卸載而消失：用之前先確認還在清單裡
   a wrapped terminal may vanish with its module; check before use */
static int in_listed(grub_term_input_t t)
{
    grub_term_input_t p;
    FOR_DISABLED_TERM_INPUTS(p) if (p == t) return 1;
    FOR_ACTIVE_TERM_INPUTS(p) if (p == t) return 1;
    return 0;
}

/* 序列埠：收到的是原始位元組 / serial port: delivers raw bytes */
static int is_serial(grub_term_input_t t)
{
    return grub_strncmp(t->name, "serial", 6) == 0;
}

/* 按鍵當下的 Ctrl、Shift、Alt。UEFI 主控台的 getkeystatus 會偷看下一個按鍵，不能用；
   它的 Ctrl、Alt 已經在按鍵值裡。
   Live modifiers.  Not on the UEFI console, whose getkeystatus peeks at the
   next key; there the key value already carries Ctrl and Alt. */
static dime_u32 live_status(grub_term_input_t t)
{
#ifdef GRUB_MACHINE_EFI
    if (grub_strcmp(t->name, "console") == 0) return 0;
#endif
    return t->getkeystatus ? (dime_u32) t->getkeystatus(t) : 0;
}

#ifdef DIME_GRUB_TEST
static void dump_log(void)
{
    int i;
    bar_erase();
    grub_printf("\nLOG-BEGIN\n");
    for (i = 0; i < tlogn; i++) grub_printf("%x%c", (unsigned) tlog[i], (i & 7) == 7 ? '\n' : ' ');
    grub_printf("\nLOG-END\n");
}
#endif

/* 一個鍵交給 dime，結果放進佇列 / give a key to dime and queue the result */
static void process(int key, dime_u32 status)
{
    dime_u8 sh;
    dime_u16 ax = grub_to_bios((dime_u32) key, status, &sh), r, n, j;
    dime_char32 buf[16];
#ifdef DIME_GRUB_TEST
    if (key == GRUB_TERM_KEY_F10) { dump_log(); return; }       /* 測試用：印出紀錄 / dump the log */
    tl('G'); tl((dime_u32) key); tl(status);
#endif
    r = ax ? dos_key(&D.dos, ax, sh) : 0;
    while ((n = dime_take_commit(D.ctx, buf, 16)) != 0)
        for (j = 0; j < n; j++) q_put((int) buf[j]);
    if (!(r & DIME_R_CONSUMED)) q_put(key);
    D.dirty = 1;
#ifdef DIME_GRUB_TEST
    {
        static dime_char32 cells[DOS_BARCELLS];
        int bn = dos_bar(&D.dos, cells, 0), i;
        tl('B'); tl((dime_u32) bn);
        for (i = 0; i < bn; i++) tl(cells[i]);
    }
#endif
}

/* GRUB 的輸入終端機：讀下層終端機並處理 / GRUB input terminal: read the terminals underneath and process */
static int dime_getkey(struct grub_term_input *term)
{
    int i;
    (void) term;
    for (i = 0; D.qh == D.qt && i < D.nunder; i++) {
        grub_term_input_t t = D.under[i];
        dime_u32 st;
        int k;
        if (!in_listed(t)) continue;
        k = t->getkey(t);
        if (k == GRUB_TERM_NO_KEY) continue;
        st = live_status(t);
        if (is_serial(t)) {
            if (k == GRUB_TERM_ESC) {           /* 終端機的 Alt+字元 = Esc 加字元，GRUB 已經收在一起 */
                int k2 = t->getkey(t);          /* Alt+鍵會變成 Esc 加那個鍵 / Alt+key arrives as Esc plus the key */
                if (k2 > ' ' && k2 < 0x7F) k = k2 | GRUB_TERM_ALT;
                else if (k2 != GRUB_TERM_NO_KEY) { process(k, st); k = k2; }
            } else if (k >= 0x80 && k <= 0xFF) {        /* 貼上的 UTF-8 / pasted UTF-8 */
                dime_u32 c;
                int r = grub_utf8_feed((dime_u8) k, &D.u8st, &D.u8acc, &c);
                if (r == 0) { i--; continue; }
                if (r > 0) k = (int) c;
            } else D.u8st = 0;
        }
        process(k, st);
    }
    if (D.qh != D.qt) {
        if (D.nbar) { bar_erase(); D.dirty = 1; }
        return q_get();
    }
    if (D.dirty) bar_draw();
    return GRUB_TERM_NO_KEY;
}

/* 修飾鍵狀態直接問下層 / ask the terminals underneath for the modifiers */
static int dime_getkeystatus(struct grub_term_input *term)
{
    int i, s = 0;
    (void) term;
    for (i = 0; i < D.nunder; i++)
        if (in_listed(D.under[i]) && D.under[i]->getkeystatus)
            s |= D.under[i]->getkeystatus(D.under[i]);
    return s;
}

static struct grub_term_input dime_term = {
    .name = "dime",
    .getkey = dime_getkey,
    .getkeystatus = dime_getkeystatus,
};

/* 關閉：撤銷我們的終端機，把原本的放回去 / off: unregister our terminal and put the originals back */
static void term_off(void)
{
    int i;
    if (!D.on) return;
    bar_erase();
    grub_term_unregister_input(&dime_term);
    for (i = D.nunder - 1; i >= 0; i--)
        if (in_listed(D.under[i])) {
            grub_list_remove(GRUB_AS_LIST(D.under[i]));
            grub_list_push(GRUB_AS_LIST_P(&grub_term_inputs), GRUB_AS_LIST(D.under[i]));
        }
    D.nunder = 0;
    D.on = 0;
}

/* 開啟：以我們的終端機取代目前的輸入終端機 / on: replace the active input terminals with ours */
static grub_err_t term_on(void)
{
    grub_term_output_t o;
    int uni = 0;
    if (!D.ctx || !dime_engine_count(D.ctx))
        return grub_error(GRUB_ERR_BAD_ARGUMENT, "attach a DIME table first");
    term_off();
    /* 直接把終端機搬到「停用」清單，不呼叫 fini：硬體保持原狀，我們繼續讀它
       move the terminals to the disabled list without fini; we keep reading them */
    while (grub_term_inputs && D.nunder < NUNDER) {
        grub_term_input_t t = grub_term_inputs;
        D.under[D.nunder++] = t;
        grub_list_remove(GRUB_AS_LIST(t));
        grub_list_push(GRUB_AS_LIST_P(&grub_term_inputs_disabled), GRUB_AS_LIST(t));
    }
    if (!D.nunder) return grub_error(GRUB_ERR_BAD_DEVICE, "no active input terminal");
    D.qh = D.qt = 0;
    D.u8st = 0;
    grub_term_register_input_active("dime", &dime_term);
    D.on = 1;
    D.dirty = 1;
    FOR_ACTIVE_TERM_OUTPUTS(o) if (out_unicode(o)) uni = 1;
    if (!uni)
        grub_printf("dime: this console cannot show CJK text; use gfxterm or a UTF-8 serial terminal.\n");
    return GRUB_ERR_NONE;
}

/* ---------------- 載入檔案 / files ---------------- */

/* 整個檔案讀進記憶體 / read a whole file into memory */
static grub_err_t load(const char *name, grub_uint8_t **data, grub_size_t *size)
{
    grub_file_t f = grub_file_open(name, GRUB_FILE_TYPE_KEYBOARD_LAYOUT);
    grub_off_t n;
    if (!f) return grub_errno;
    n = grub_file_size(f);
    if (n == GRUB_FILE_SIZE_UNKNOWN || n < 64 || n > 0x7FFFFFFF) {
        grub_file_close(f);
        return grub_error(GRUB_ERR_BAD_FILE_TYPE, "`%s' is not a DIME file", name);
    }
    *data = grub_malloc((grub_size_t) n);
    if (*data && grub_file_read(f, *data, (grub_size_t) n) != (grub_ssize_t) n) {
        if (!grub_errno) grub_error(GRUB_ERR_READ_ERROR, "premature end of file %s", name);
        grub_free(*data);
        *data = 0;
    }
    grub_file_close(f);
    *size = (grub_size_t) n;
    return *data ? GRUB_ERR_NONE : grub_errno;
}

/* 第一次用到時才建立核心 / create the core context on first use */
static grub_err_t need_ctx(void)
{
    if (D.ctx) return GRUB_ERR_NONE;
    D.env.read = t_read;
    D.mem = grub_malloc(dime_ctx_size());
    if (!D.mem) return grub_errno;
    D.ctx = dime_init(D.mem, dime_ctx_size(), &D.env);
    return D.ctx ? GRUB_ERR_NONE : grub_error(GRUB_ERR_OUT_OF_MEMORY, "dime_init failed");
}

/* 讀一個字表並掛上 / load a table and attach it */
static grub_err_t attach(const char *name)
{
    int r;
    if (need_ctx()) return grub_errno;
    if (D.ntab >= NTAB) return grub_error(GRUB_ERR_OUT_OF_RANGE, "too many DIME tables");
    if (load(name, &D.tab[D.ntab], &D.size[D.ntab])) return grub_errno;
    r = dime_attach(D.ctx, (dime_u16) D.ntab);
    if (r < 0) {
        grub_free(D.tab[D.ntab]);
        D.tab[D.ntab] = 0;
        return grub_error(GRUB_ERR_BAD_FILE_TYPE, "cannot use table `%s' (%d)", name, r);
    }
    D.ntab++;
    if (!D.ime) {
        dos_ime_init(&D.dos, D.ctx);
        D.dos.chinese = 0;              /* 選單的快速鍵（c、e…）要能用 / keep menu hotkeys working */
        D.ime = 1;
    }
    return GRUB_ERR_NONE;
}

/* 載入學習表 / load a user dictionary */
static grub_err_t usrload(const char *name)
{
    grub_uint8_t *p;
    grub_size_t n, off;
    int bad;
    if (!D.ctx) return grub_error(GRUB_ERR_BAD_ARGUMENT, "attach a DIME table first");
    if (load(name, &p, &n)) return grub_errno;
    for (off = 0; off < n; off += 4096)
        dime_userdict_write(D.ctx, (dime_u32) off, p + off, (dime_u16) (n - off > 4096 ? 4096 : n - off));
    bad = dime_userdict_end(D.ctx);
    grub_free(p);
    return bad ? grub_error(GRUB_ERR_BAD_FILE_TYPE, "bad learned-phrase file `%s'", name) : GRUB_ERR_NONE;
}

/* ---------------- dime read：不必修改 GRUB 的行輸入 / line input for stock GRUB ----------------
 * GRUB 自己的指令列只收 ASCII（要套 patches/ 裡的修補才收中文），這裡的不受限制。
 * GRUB's own command line takes ASCII only unless patched; this one does not. */

/* 可以放進文字行的字 / a character that belongs in a line of text */
static int is_text(int k)
{
    return (k >= 0x20 && k < 0x7F) || (k >= 0xA0 && k < 0x110000 && !(k & GRUB_TERM_EXTENDED));
}

/* 位置：顯示到第 n 個字之後的座標。雙寬字放不下就換行；最後一欄不用
   position after n characters; wide characters wrap whole, the last column stays empty */
static void walk(grub_term_output_t t, int x0, const grub_uint32_t *s, int n, int *x, int *y)
{
    int w = (int) grub_term_width(t) - 1, i;
    *x = x0; *y = 0;
    for (i = 0; i < n; i++) {
        int cw = cwidth(t, s[i]);
        if (*x + cw > w) { *x = 0; ++*y; }
        *x += cw;
    }
}

struct rterm { grub_term_output_t t; int x0, y0; };

/* 從第 from 個字開始重畫，後面多擦 old 個字原本佔的位置，游標停在 pos
   redraw from character `from`, blank what the old text covered, leave the cursor at pos */
static void redraw(struct rterm *r, int nr, const grub_uint32_t *s, int n, int from, int pos, const int *oldend)
{
    int i, k, x, y, h, w, cur;
    for (i = 0; i < nr; i++) {
        grub_term_output_t t = r[i].t;
        if (!out_active(t)) continue;
        h = (int) grub_term_height(t);
        w = (int) grub_term_width(t) - 1;
        grub_term_setcursor(t, 0);
        walk(t, r[i].x0, s, from, &x, &y);
        if (r[i].y0 + y >= 0)
            grub_term_gotoxy(t, (struct grub_term_coordinate) { x, r[i].y0 + y });
        cur = y;
#define NEWROW() do { while (x < w) { grub_putcode(' ', t); x++; }                          \
                      grub_putcode('\n', t); x = 0; cur++;                                   \
                      if (r[i].y0 + cur >= h) r[i].y0--; } while (0)
        for (k = from; k < n; k++) {
            int cw = cwidth(t, s[k]);
            if (x + cw > w) NEWROW();
            grub_putcode(s[k], t);
            x += cw;
        }
        while (cur * w + x < oldend[i]) {       /* 擦掉縮短的部分 / blank the tail */
            if (x + 1 > w) NEWROW();
            grub_putcode(' ', t);
            x++;
        }
#undef NEWROW
        walk(t, r[i].x0, s, pos, &x, &y);
        if (r[i].y0 + y >= 0)
            grub_term_gotoxy(t, (struct grub_term_coordinate) { x, r[i].y0 + y });
        grub_term_setcursor(t, 1);
        grub_term_refresh(t);
    }
}

/* dime read：讀一行 UTF-8 文字存進 GRUB 變數 / dime read: read a line of UTF-8 into a GRUB variable */
static grub_err_t read_line(const char *var, const char *prompt)
{
    grub_uint32_t *s = grub_calloc(LINEMAX + 1, sizeof *s);
    struct rterm r[NOUT];
    int oldend[NOUT];
    grub_term_output_t t;
    int n = 0, pos = 0, nr = 0, k, i, cancel = 0;
    char *u8;
    if (!s) return grub_errno;
    if (prompt) grub_xputs(prompt);
    FOR_ACTIVE_TERM_OUTPUTS(t) if (nr < NOUT) {
        struct grub_term_coordinate c = grub_term_getxy(t);
        r[nr].t = t; r[nr].x0 = c.x; r[nr++].y0 = c.y;
    }
    while ((k = grub_getkey()) != '\r' && k != '\n') {
        int from = pos, on = n;
        for (i = 0; i < nr; i++) {
            int x, y;
            walk(r[i].t, r[i].x0, s, n, &x, &y);
            oldend[i] = y * ((int) grub_term_width(r[i].t) - 1) + x;
        }
        if (k == GRUB_TERM_ESC) { cancel = 1; break; }
        else if (k == GRUB_TERM_KEY_LEFT || k == (GRUB_TERM_CTRL | 'b')) { if (pos) pos--; }
        else if (k == GRUB_TERM_KEY_RIGHT || k == (GRUB_TERM_CTRL | 'f')) { if (pos < n) pos++; }
        else if (k == GRUB_TERM_KEY_HOME || k == (GRUB_TERM_CTRL | 'a')) pos = 0;
        else if (k == GRUB_TERM_KEY_END || k == (GRUB_TERM_CTRL | 'e')) pos = n;
        else if (k == (GRUB_TERM_CTRL | 'u')) {
            grub_memmove(s, s + pos, (n - pos) * sizeof *s);
            n -= pos; pos = 0;
        } else if (k == (GRUB_TERM_CTRL | 'k')) n = pos;
        else {
            if ((k == GRUB_TERM_BACKSPACE || k == (GRUB_TERM_CTRL | 'h')) && pos) { pos--; k = GRUB_TERM_KEY_DC; }
            if (k == GRUB_TERM_KEY_DC || k == (GRUB_TERM_CTRL | 'd')) {
                if (pos < n) {
                    grub_memmove(s + pos, s + pos + 1, (n - pos - 1) * sizeof *s);
                    n--;
                }
            } else if (is_text(k) && n < LINEMAX) {
                grub_memmove(s + pos + 1, s + pos, (n - pos) * sizeof *s);
                s[pos++] = (grub_uint32_t) k;
                n++;
            }
        }
        if (pos < from) from = pos;
        redraw(r, nr, s, n, n == on && from == pos ? n : from, pos, oldend);
    }
    if (!cancel) {                              /* 游標移到行尾再換行 / newline after the text */
        for (i = 0; i < nr; i++) oldend[i] = 0;
        redraw(r, nr, s, n, n, n, oldend);
    }
    grub_xputs("\n");
    grub_refresh();
    if (cancel) { grub_free(s); return grub_error(GRUB_ERR_TEST_FAILURE, "cancelled"); }
    u8 = grub_ucs4_to_utf8_alloc(s, n);
    grub_free(s);
    if (!u8) return grub_errno;
    grub_env_set(var, u8);
    grub_free(u8);
    return grub_errno;
}

/* ---------------- 指令 / command ---------------- */

/* s 是 list 的第幾個，沒有是 -1 / index of s in list, or -1 */
static int word(const char *s, const char *const *list)
{
    int i;
    for (i = 0; list[i]; i++) if (grub_strcmp(s, list[i]) == 0) return i;
    return -1;
}

/* dime 指令的分派 / dispatch the dime command */
static grub_err_t cmd_dime(grub_command_t cmd, int argc, char **args)
{
    static const char *const subs[] = { "attach", "on", "off", "read", "layout", "mark", "usrload", "status",
#ifdef DIME_GRUB_TEST
                                        "log",
#endif
                                        0 };
    static const char *const lays[] = { "std", "eten26", "hsu", 0 };
    static const char *const marks[] = { "off", "on", "ascii", 0 };
    int i, sub = argc ? word(args[0], subs) : -1;
    (void) cmd;
    if ((sub == 0 || (sub >= 3 && sub <= 6)) && argc < 2) sub = -1;
    switch (sub) {
    case 0:
        for (i = 1; i < argc; i++) if (attach(args[i])) return grub_errno;
        return GRUB_ERR_NONE;
    case 1: return term_on();
    case 2: term_off(); return GRUB_ERR_NONE;
    case 3: return read_line(args[1], argc > 2 ? args[2] : 0);
    case 4: case 5:
        if (!D.ime) return grub_error(GRUB_ERR_BAD_ARGUMENT, "attach a DIME table first");
        i = word(args[1], sub == 4 ? lays : marks);
        if (i < 0) break;
        if (sub == 4) dos_ime_set_layout(&D.dos, (dime_u8) i);
        else dos_ime_set_mark(&D.dos, i, 0, 0);
        D.dirty = 1;
        return GRUB_ERR_NONE;
    case 6: return usrload(args[1]);
    case 7:
        grub_printf("dime: %s, %d tables, %d engines, %lu bytes used\n", D.on ? "on" : "off", D.ntab,
                    D.ctx ? dime_engine_count(D.ctx) : 0, D.ctx ? (unsigned long) dime_mem_used(D.ctx) : 0UL);
        return GRUB_ERR_NONE;
#ifdef DIME_GRUB_TEST
    case 8:                                     /* 開始測試紀錄 / start the test log */
        if (!tlog) tlog = grub_malloc(TLOGMAX * sizeof *tlog);
        tlogn = 0;
        return grub_errno;
#endif
    }
    return grub_error(GRUB_ERR_BAD_ARGUMENT, "usage: dime attach FILE... | on | off | read VAR [PROMPT] | "
                      "layout std|eten26|hsu | mark on|ascii|off | usrload FILE | status");
}

static grub_command_t cmd;

/* 模組載入與卸載 / module load and unload */
GRUB_MOD_INIT(dime)
{
    cmd = grub_register_command("dime", cmd_dime,
                                "attach FILE... | on | off | read VAR [PROMPT] | layout std|eten26|hsu | "
                                "mark on|ascii|off | usrload FILE | status",
                                "DIME input method (Bopomofo, Cangjie, kana-kanji, Hangul).");
}

GRUB_MOD_FINI(dime)
{
    int i;
    term_off();
    grub_unregister_command(cmd);
    for (i = 0; i < D.ntab; i++) grub_free(D.tab[i]);
    grub_free(D.mem);
}
