/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dimelp.c - DIME 的 libpayload 前端：輸入裝置、漢字顯示、組字列、行輸入
 *            libpayload frontend: input driver, CJK output, IME bar, line input
 *
 * 運作方式 / how it works
 *   - 輸入：把 console_in 換成我們的驅動程式，由我們去讀原本的鍵盤（PS/2、USB、序列埠）。
 *     USB 鍵盤可以晚點才插上：每次輪詢都檢查有沒有新加入的驅動程式。
 *   - 輸出：載入字型後，取代 framebuffer 主控台的輸出驅動程式，解開 UTF-8，
 *     ASCII 照原本的方式畫，其他字用點陣字型畫成兩格寬。序列埠原樣收到 UTF-8。
 *   - 組字列只在中文模式、等按鍵的時候出現。framebuffer 上先存下底下的畫面，收起時原樣還原；
 *     序列埠畫在最後一列（ANSI 控制碼），收起時清成空白。
 *   - Input: console_in is replaced by our driver, which reads the original keyboards itself (PS/2, USB,
 *     serial).  A USB keyboard may be plugged in late: every poll looks for newly added drivers.
 *   - Output: once a font is loaded, our driver replaces the framebuffer console's.  It decodes UTF-8, draws
 *     ASCII as before and other characters from the font, two cells wide.  The serial port gets the UTF-8 as is.
 *   - The bar exists only while waiting for a key in Chinese mode.  On the framebuffer the pixels underneath are
 *     saved and restored; on the serial port it is drawn in the last row with ANSI codes and blanked afterwards.
 * ========================================================================== */
#include <libpayload-config.h>
#include <libpayload.h>
#include <cbfs.h>
#include <keycodes.h>
#include <usb/usb.h>
#include <video_console.h>
#include "dime.h"
#include "doskey.h"
#include "epglue.h"
#include "efikey.h"
#include "lpkey.h"
#include "termkey.h"
#include "dimelp.h"

#define NTAB DIME_MAX_TABLES
#define NIN  8
#define QMAX 512

#define VID CONFIG(LP_COREBOOT_VIDEO_CONSOLE)
#define SER CONFIG(LP_SERIAL_CONSOLE)

static struct {
    dime_env env;
    dime_ctx *ctx;
    dos_ime dos;
    const u8 *tab[NTAB];
    size_t size[NTAB];
    int ntab, on;
    struct console_input_driver *in[NIN];       /* 原本的輸入驅動程式 / the original drivers */
    int nin;
    int q[QMAX], qh, qt;                        /* 要交給 payload 的按鍵 / keys for the payload */
    termkey tk;
    u64 esc_at;
    int dirty, bar;                             /* bar：組字列在畫面上 / the bar is on screen */
    int srows, scols;
    /* 顯示 / display */
    const u8 *gly;
    ep_glyinfo gi;
    int con;                                    /* 已取代影像主控台的輸出 / output driver replaced */
    u8 *save;                                   /* 組字列底下的畫面 / pixels under the bar */
    int saverow;
    u32 u8acc; int u8need;
} D = { .srows = 24, .scols = 80 };

#ifdef DIME_LP_TEST
/* 測試紀錄 / test log: K key mod scan | U n bytes | O key... | B n cells */
static u32 *tlog;
static int tlogn;
#define TLOGMAX 65536
static void tl(u32 v)
{
    if (!tlog) tlog = malloc(TLOGMAX * sizeof *tlog);
    if (tlog && tlogn < TLOGMAX) tlog[tlogn++] = v;
}
static void dump_log(void)
{
    int i;
    dimelp_bar_hide();
    printf("\nLOG-BEGIN\n");
    for (i = 0; i < tlogn; i++) printf("%x%c", (unsigned) tlog[i], (i & 7) == 7 ? '\n' : ' ');
    printf("\nLOG-END\n");
}
#endif

/* ==================== 字表 / tables ==================== */

/* 核心的 read 回呼：字表在記憶體 / the core's read callback; tables are in memory */
static int t_read(void *user, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    (void) user;
    if (t >= NTAB || !D.tab[t] || off > D.size[t] || len > D.size[t] - off) return -1;
    memcpy(dst, D.tab[t] + off, len);
    return 0;
}

/* 公開函式的說明在 dimelp.h / public functions are described in dimelp.h */
int dimelp_attach(const void *table, size_t size)
{
    int r;
    if (!D.ctx) {
        void *mem = malloc(dime_ctx_size());
        if (!mem) return DIME_E_NOMEM;
        D.env.read = t_read;
        D.ctx = dime_init(mem, dime_ctx_size(), &D.env);
        if (!D.ctx) { free(mem); return DIME_E_NOMEM; }
    }
    if (D.ntab >= NTAB) return DIME_E_FULL;
    D.tab[D.ntab] = table;
    D.size[D.ntab] = size;
    r = dime_attach(D.ctx, (dime_u16) D.ntab);
    if (r < 0) { D.tab[D.ntab] = NULL; return r; }
    if (!D.ntab++) {
        dos_ime_init(&D.dos, D.ctx);
        D.dos.chinese = 0;
        termkey_init(&D.tk);
    }
    return 0;
}

int dimelp_attach_cbfs(const char *name)
{
    size_t n = 0;
    void *p = cbfs_map(name, &n);
    int r;
    if (!p) return DIME_E_READ;
    r = dimelp_attach(p, n);
    if (r < 0) cbfs_unmap(p);
    return r;
}

void dimelp_layout(int layout) { if (D.ntab) { dos_ime_set_layout(&D.dos, (dime_u8) layout); D.dirty = 1; } }
void dimelp_mark(int mode)     { if (D.ntab) { dos_ime_set_mark(&D.dos, mode, NULL, NULL); D.dirty = 1; } }
void dimelp_serial_size(int rows, int cols) { D.srows = rows; D.scols = cols; }

int dimelp_usrload(const void *data, size_t size)
{
    size_t off;
    if (!D.ctx) return DIME_E_NOTARGET;
    for (off = 0; off < size; off += 4096)
        dime_userdict_write(D.ctx, (dime_u32) off, (const u8 *) data + off,
                            (dime_u16) (size - off > 4096 ? 4096 : size - off));
    return dime_userdict_end(D.ctx);
}

size_t dimelp_usrsave(void *buf, size_t max)
{
    size_t n, off;
    if (!D.ctx) return 0;
    n = dime_userdict_bytes(D.ctx);
    if (buf && max >= n)
        for (off = 0; off < n; off += 4096)
            dime_userdict_read(D.ctx, (dime_u32) off, (u8 *) buf + off, (dime_u16) (n - off > 4096 ? 4096 : n - off));
    return n;
}

/* ==================== 顯示 / display ==================== */

/* DTRE 的 libpayload 前端（dtre_lp.h）：有連結而且開著時，畫字、游標、組字列都用它。
   弱符號：沒有連結時位址是 0
   DTRE's libpayload front end: used for text, cursor and bar when linked in and on.  Weak, so
   the addresses are 0 without it. */
#define WEAK __attribute__((weak))
extern int  dtre_lp_size(int *cols, int *rows) WEAK;
extern void dtre_lp_get_cursor(int *x, int *y) WEAK;
extern void dtre_lp_set_cursor(int x, int y) WEAK;
extern void dtre_lp_cursor(int show) WEAK;
extern void dtre_lp_put(u32 cp) WEAK;
extern int  dtre_lp_width(u32 cp) WEAK;
extern int  dtre_lp_bar(const u32 *text, const u8 *attr, int n, const u32 *mark, int mark_n, u8 mark_attr, u8 fill) WEAK;

/* DTRE 有連結進來而且正在顯示 / DTRE is linked in and active */
static int dtre_on(void)
{
    int c, r;
    return dtre_lp_size && !dtre_lp_size(&c, &r);
}

/* 一個字佔幾格 / cells taken by a character */
static int cwid(u32 c) { return c < 0x80 ? 1 : 2; }

/* 編成 UTF-8，回傳長度 / encode as UTF-8, returning the length */
static int enc8(u32 c, char *p)
{
    if (c < 0x80) { p[0] = (char) c; return 1; }
    if (c < 0x800) { p[0] = (char) (0xC0 | c >> 6); p[1] = (char) (0x80 | (c & 63)); return 2; }
    if (c < 0x10000) {
        p[0] = (char) (0xE0 | c >> 12); p[1] = (char) (0x80 | ((c >> 6) & 63)); p[2] = (char) (0x80 | (c & 63));
        return 3;
    }
    p[0] = (char) (0xF0 | c >> 18); p[1] = (char) (0x80 | ((c >> 12) & 63));
    p[2] = (char) (0x80 | ((c >> 6) & 63)); p[3] = (char) (0x80 | (c & 63));
    return 4;
}

/* 增量解碼：回傳 1 = *out 有效 / incremental decoder: 1 = *out is valid */
static int dec8(u8 b, u32 *acc, int *need, u32 *out)
{
    if (*need && (b & 0xC0) == 0x80) {
        *acc = *acc << 6 | (b & 63);
        if (--*need) return 0;
        *out = *acc;
        return 1;
    }
    *need = 0;
    if (b < 0x80) { *out = b; return 1; }
    if (b >= 0xC2 && b <= 0xDF) { *acc = b & 31; *need = 1; }
    else if (b >= 0xE0 && b <= 0xEF) { *acc = b & 15; *need = 2; }
    else if (b >= 0xF0 && b <= 0xF4) { *acc = b & 7; *need = 3; }
    return 0;
}

#if VID
/* libpayload 影像主控台的字格大小與 8x16 字型（drivers/video/font.c，沒有公開標頭檔）
   cell size and font of the video console; no public header declares them */
extern int font_width, font_height, font_scale;
extern unsigned char font8x16[];

static int vid_rows, vid_cols;

/* 文字格左上角在 framebuffer 的位址 / framebuffer address of a text cell */
static u8 *fb_cell(int row, int col)
{
    const struct cb_framebuffer *f = &lib_sysinfo.framebuffer;
    u8 *p = (u8 *) phys_to_virt((uintptr_t) f->physical_address);
#if CONFIG(LP_COREBOOT_VIDEO_CENTERED)              /* 和 corebootfb.c 同樣置中 / centred as corebootfb.c does */
    if (vid_cols == 80 && vid_rows == 25)
        p += (f->x_resolution - 80 * font_width) / 2 * (f->bits_per_pixel / 8) +
             (f->y_resolution - 25 * font_height) / 2 * f->bytes_per_line;
#endif
    /* corebootfb.c 畫字時整體往右 1 點，這裡跟著 / corebootfb.c draws one pixel to the right */
    return p + row * font_height * f->bytes_per_line + (col * font_width + 1) * (f->bits_per_pixel / 8);
}

/* 16 色的顏色編號換成像素值 / pixel value of one of the 16 colours */
static u32 fb_color(int c)
{
    const struct cb_framebuffer *f = &lib_sysinfo.framebuffer;
    int hi = (c & 8) ? 0x55 : 0;
    int r = ((c & 4) ? 0xAA : 0) + hi, g = ((c & 2) ? 0xAA : 0) + hi, b = ((c & 1) ? 0xAA : 0) + hi;
    if (c == 6) g = 0x55;                           /* 棕色 / brown */
    if (f->bits_per_pixel <= 8) return c;
    return (u32) (r >> (8 - f->red_mask_size)) << f->red_mask_pos |
           (u32) (g >> (8 - f->green_mask_size)) << f->green_mask_pos |
           (u32) (b >> (8 - f->blue_mask_size)) << f->blue_mask_pos;
}

/* 在字格上直接畫一個字，attr 同 VGA（背景高 4 位元）。回傳格數。
   draw one character on the cells; VGA-style attribute; returns the cell count */
static int fb_glyph(int row, int col, u32 c, int attr)
{
    const struct cb_framebuffer *f = &lib_sysinfo.framebuffer;
    const int bpp = f->bits_per_pixel / 8, sc = font_scale, cells = cwid(c);
    const u32 fg = fb_color(attr & 15), bg = fb_color(attr >> 4 & 15);
    const int gh = font_height / sc, gw = cells * font_width / sc;
    const u8 *bits = NULL;
    u8 diy[128];
    int rb = 1, w = 8, h = 16, x0 = 0, y0 = 0, x, y;
    u8 *line = fb_cell(row, col);
    if (c < 0x80) bits = font8x16 + c * 16;
    else if (D.gly) {
        long k = ep_glyph_find(D.gly + D.gi.index, D.gi.count, c);
        if (k >= 0) {
            bits = D.gly + D.gi.glyphs + (u32) k * D.gi.size;
            rb = D.gi.rowbytes; w = D.gi.w; h = D.gi.h;
            x0 = (gw - w) / 2; y0 = (gh - h) / 2;   /* 小字型置中 / centre small fonts */
        } else if (ep_glyph_diy(&D.gi, c, diy)) {   /* 還沒造的字 / a private-use character not drawn yet */
            bits = diy;
            rb = D.gi.rowbytes; w = D.gi.w; h = D.gi.h;
            x0 = (gw - w) / 2; y0 = (gh - h) / 2;
        }
    }
    for (y = 0; y < font_height; y++, line += f->bytes_per_line) {
        u8 *p = line;
        for (x = 0; x < cells * font_width; x++, p += bpp) {
            int gx = x / sc - x0, gy = y / sc - y0, on;
            u32 v;
            if (c == 0x3000) on = 0;                /* 全形空白 / ideographic space */
            else if (bits) on = gx >= 0 && gx < w && gy >= 0 && gy < h && (bits[gy * rb + (gx >> 3)] & (0x80 >> (gx & 7)));
            else on = (x / sc == 1 || x / sc == gw - 2 || y / sc == 1 || y / sc == gh - 2) &&      /* 缺字：方框 / box */
                      x / sc > 0 && x / sc < gw - 1 && y / sc > 0 && y / sc < gh - 1;
            v = on ? fg : bg;
            switch (bpp) {
            case 1: *p = (u8) v; break;
            case 2: *(u16 *) p = (u16) v; break;
            case 3: p[0] = (u8) v; p[1] = (u8) (v >> 8); p[2] = (u8) (v >> 16); break;
            case 4: *(u32 *) p = v; break;
            }
        }
    }
    return cells;
}

/* 螢幕能不能用，順便取得行列數 / is there a usable screen?  Also fetches its size */
static int vid_ok(void)
{
    unsigned int r, c;
    if (dtre_on()) { dtre_lp_size(&vid_cols, &vid_rows); return 1; }
    if (!lib_sysinfo.framebuffer.physical_address) return 0;
    video_get_rows_cols(&r, &c);
    vid_rows = (int) r; vid_cols = (int) c;
    return vid_rows > 2 && vid_cols > 20 && font_scale > 0;
}

/* 游標的讀取與設定；有 DTRE 就問它 / get and set the cursor, through DTRE if active */
static void vid_getcur(unsigned int *x, unsigned int *y)
{
    unsigned int en;
    int a, b;
    if (!dtre_on()) { video_console_get_cursor(x, y, &en); return; }
    dtre_lp_get_cursor(&a, &b);
    *x = (unsigned) a; *y = (unsigned) b;
}

static void vid_setcur(unsigned int x, unsigned int y)
{
    if (dtre_on()) dtre_lp_set_cursor((int) x, (int) y);
    else video_console_set_cursor(x, y);
}

/* 影像主控台印一個字 / print one character on the video console */
static void vid_put(u32 c)
{
    unsigned int x, y, en;
    if (dtre_on()) { dtre_lp_put(c); return; }
    if (c < 0x80) { video_console_putchar(c); return; }
    video_console_get_cursor(&x, &y, &en);
    if ((int) x + 2 > vid_cols) {                   /* 放不下整個字就換行 / wrap whole characters */
        video_console_putchar('\n');
        video_console_get_cursor(&x, &y, &en);
    }
    /* 主控台的字元緩衝區記成空白，之後的捲動、游標才不會畫出別的東西
       record blanks in the console's own character buffer, so that later scrolling and the cursor draw nothing else */
    video_console_putc((u8) y, (u8) x, ' ' | 0x700);
    video_console_putc((u8) y, (u8) (x + 1), ' ' | 0x700);
    /* 先移游標再畫：主控台搬走游標時會重畫舊位置那一格，後畫才不會被擦掉半個字。
       移動可能造成換列或捲動，所以由新位置反推這個字在哪一列
       move first: the console repaints the cell its cursor leaves.  The move may
       wrap or scroll, so derive the row from where the cursor ended up */
    video_console_set_cursor(x + 2, y);
    if ((int) x + 2 >= vid_cols) {
        unsigned int nx;
        video_console_get_cursor(&nx, &y, &en);
        y--;
    }
    fb_glyph((int) y, (int) x, c, 0x07);
}

/* 取代原本的影像主控台輸出驅動程式 / replaces the video console's output driver */
static void con_write(const void *buf, size_t n)
{
    const u8 *p = buf;
    dimelp_bar_hide();
    while (n--) {
        u32 c;
        if (dec8(*p++, &D.u8acc, &D.u8need, &c)) vid_put(c);
    }
}
static struct console_output_driver con_drv = { .write = con_write };
#endif /* VID */

int dimelp_font(const void *glyphs, size_t size)
{
    if (size < 32 || ep_glyph_info(glyphs, size < EP_GLYHDR ? (int) size : EP_GLYHDR, &D.gi) < 0 ||
        D.gi.glyphs + D.gi.count * D.gi.size > size)
        return DIME_E_FORMAT;
    D.gly = glyphs;
#if VID
    if (!D.con && !dtre_on() && vid_ok() && console_remove_output_driver(video_console_putchar)) {
        console_add_output_driver(&con_drv);
        D.con = 1;
    }
#endif
    return 0;
}

int dimelp_font_cbfs(const char *name)
{
    size_t n = 0;
    void *p = cbfs_map(name, &n);
    int r;
    if (!p) return DIME_E_READ;
    r = dimelp_font(p, n);
    if (r < 0) cbfs_unmap(p);
    return r;
}

/* ==================== 組字列 / the IME bar ==================== */

#if SER
/* 序列埠輸出（UTF-8） / serial output in UTF-8 */
static void ser_puts(const char *s) { while (*s) serial_putchar((u8) *s++); }
static void ser_put(u32 c) { char b[4]; int n = enc8(c, b), i; for (i = 0; i < n; i++) serial_putchar((u8) b[i]); }
static int ser_ok(void) { return lib_sysinfo.cb_serial != 0; }
#endif

#if VID
/* 保存或還原組字列蓋住的畫面 / save or restore the pixels under the bar */
static void bar_pixels(int restore)
{
    const struct cb_framebuffer *f = &lib_sysinfo.framebuffer;
    const size_t w = (size_t) vid_cols * font_width * (f->bits_per_pixel / 8);
    u8 *p = fb_cell(D.saverow, 0);
    int y;
    for (y = 0; y < font_height; y++, p += f->bytes_per_line)
        if (!restore) memcpy(D.save + y * w, p, w);
        else if (D.save) memcpy(p, D.save + y * w, w);
        else memset(p, 0, w);
}
#endif

/* all = 0：接下來要輸出文字。DTRE 的組字列在文字下方獨立一列，不必收
   all = 0: text output follows.  DTRE's bar has a line of its own and may stay */
static void bar_hide(int all)
{
#if VID
    if (all && dtre_on()) dtre_lp_bar(NULL, NULL, 0, NULL, 0, 0, 0);
#endif
    if (!D.bar) return;
    D.bar = 0;
    D.dirty = 1;
#if VID
    if (D.saverow >= 0) bar_pixels(1);
#endif
#if SER
    if (ser_ok()) {
        char b[32];
        snprintf(b, sizeof b, "\0337\033[%d;1H\033[K\0338", D.srows);
        ser_puts(b);
    }
#endif
}

void dimelp_bar_hide(void) { bar_hide(1); }

/* 在螢幕和序列終端機畫組字列 / draw the bar on the screen and the serial terminal */
static void bar_show(void)
{
    static dime_char32 cells[DOS_BARCELLS];
    static dime_u8 attr[DOS_BARCELLS];
    const dime_char32 *m;
    int n, mn, k, x, mw = 0;
    bar_hide(!D.dos.chinese);
    D.dirty = 0;
    if (!D.dos.chinese) return;
    n = dos_bar(&D.dos, cells, attr);
    mn = dos_ime_mark(&D.dos, &m);
    for (k = 0; k < mn; k++) mw += cwid(m[k]);
#if VID
    D.saverow = -1;
    if (dtre_on()) {
        dtre_lp_bar((const u32 *) cells, attr, n, (const u32 *) m, mn, DOS_A_MARK, DOS_A_BAR);
    } else if (vid_ok()) {
        unsigned int cx, cy, en;
        const int lim = vid_cols - (mw ? mw + 1 : 0);
        video_console_get_cursor(&cx, &cy, &en);
        D.saverow = (int) cy == vid_rows - 1 ? 0 : vid_rows - 1;    /* 不蓋住正在打字的那一列 / not the input row */
        if (!D.save) D.save = malloc((size_t) vid_cols * font_width * (lib_sysinfo.framebuffer.bits_per_pixel / 8) *
                                     font_height);
        if (D.save) bar_pixels(0);
        for (x = 0, k = 0; k < n && x + cwid(cells[k]) <= lim; k++) x += fb_glyph(D.saverow, x, cells[k], 0x1F);
        for (; x < vid_cols - mw; x++) fb_glyph(D.saverow, x, ' ', 0x1F);
        for (k = 0; k < mn; k++) x += fb_glyph(D.saverow, x, m[k], 0x1E);
    }
#endif
#if SER
    if (ser_ok()) {
        char b[48];
        const int lim = D.scols - 1 - (mw ? mw + 1 : 0);
        snprintf(b, sizeof b, "\0337\033[%d;1H\033[0;1;37;44m", D.srows);
        ser_puts(b);
        for (x = 0, k = 0; k < n && x + cwid(cells[k]) <= lim; k++) { ser_put(cells[k]); x += cwid(cells[k]); }
        ser_puts("\033[K");
        if (mw) {
            snprintf(b, sizeof b, "\033[%d;%dH\033[1;33;44m", D.srows, D.scols - mw);
            ser_puts(b);
            for (k = 0; k < mn; k++) ser_put(m[k]);
        }
        ser_puts("\033[0m\0338");
    }
#endif
    D.bar = 1;
}

/* ==================== 輸入 / input ==================== */

/* 交給程式的鍵，環狀佇列 / ring buffer of keys for the program */
static void q_put(int k)
{
    int t = (D.qt + 1) % QMAX;
    if (t != D.qh) { D.q[D.qt] = k; D.qt = t; }
#ifdef DIME_LP_TEST
    tl('O'); tl((u32) k);
#endif
}

/* ax：BIOS 形式；沒用掉就送出 orig[0..n) / unused keys go out unchanged */
static void feed(dime_u16 ax, dime_u8 sh, const int *orig, int n)
{
    dime_u16 r = ax ? dos_key(&D.dos, ax, sh) : 0, c, j;
    dime_char32 buf[16];
    while ((c = dime_take_commit(D.ctx, buf, 16)) != 0)
        for (j = 0; j < c; j++) {
            char b[4];
            int m = enc8(buf[j], b), i;
            for (i = 0; i < m; i++) q_put((u8) b[i]);
        }
    if (!(r & DIME_R_CONSUMED)) for (j = 0; j < n; j++) q_put(orig[j]);
    D.dirty = 1;
#ifdef DIME_LP_TEST
    {
        static dime_char32 cells[DOS_BARCELLS];
        int bn = dos_bar(&D.dos, cells, 0), i;
        tl('B'); tl((u32) bn);
        for (i = 0; i < bn; i++) tl(cells[i]);
    }
#endif
}

/* 序列終端機來的一個鍵 / a key from the serial terminal */
static void term_key(const termkey_key *k)
{
    int o[sizeof D.tk.buf], i;
    dime_u8 sh;
    dime_u16 ax = efi_to_bios(k->scan, k->uc, k->shift, &sh);
#ifdef DIME_LP_TEST
    tl('U'); tl(D.tk.n);
    for (i = 0; i < D.tk.n; i++) tl(D.tk.buf[i]);
#endif
    for (i = 0; i < D.tk.n; i++) o[i] = D.tk.buf[i];
    feed(ax, sh, o, D.tk.n);
}

/* 鍵盤來的一個鍵 / a key from a keyboard */
static void kbd_key(int key, unsigned mod, unsigned scan)
{
    dime_u8 sh;
    dime_u16 ax = lp_to_bios((dime_u32) key, mod, scan, &sh);
    if (!key && !ax) return;                        /* 放開按鍵、單獨的修飾鍵 / releases, lone modifiers */
#ifdef DIME_LP_TEST
    if (key == 0x112) { dump_log(); return; }       /* 測試版的 F10 / F10 dumps the log */
    tl('K'); tl((u32) key); tl(mod); tl(scan);
#endif
    feed(ax, sh, &key, key ? 1 : 0);
}

static struct console_input_driver drv;
extern struct console_input_driver *console_in;     /* libc/console.c；沒有公開宣告 / not declared in a header */

/* 後來才加入的驅動程式（USB 鍵盤插上）也收進來 / adopt drivers registered after us (USB hot-plug) */
static void adopt(void)
{
    struct console_input_driver *p, *next;
    int i;
    if (console_in == &drv && !drv.next) return;
    for (p = console_in; p; p = next) {
        next = p->next;
        if (p == &drv) continue;
        for (i = 0; i < D.nin && D.in[i] != p; i++) ;
        if (i == D.nin && D.nin < NIN) D.in[D.nin++] = p;
    }
    drv.next = NULL;
    console_in = &drv;
}

/* 輪詢所有輸入裝置並處理按鍵 / poll every input device and process the keys */
static void poll(void)
{
    termkey_key k;
    int i;
    adopt();
    for (i = 0; D.qh == D.qt && i < D.nin; i++) {
        struct console_input_driver *in = D.in[i];
        if (in->input_type == CONSOLE_INPUT_TYPE_UART) {
            while (D.qh == D.qt && in->havekey()) {
                D.esc_at = timer_us(0);
                if (termkey_feed(&D.tk, (u8) in->getchar(), &k) == TK_KEY) term_key(&k);
            }
            if (D.qh == D.qt && termkey_pending(&D.tk) && timer_us(D.esc_at) > 30000 &&
                termkey_flush(&D.tk, &k) == TK_KEY)                 /* 單獨的 Esc / a lone Esc */
                term_key(&k);
            continue;
        }
        while (D.qh == D.qt && in->havekey()) {
#if CONFIG(LP_PC_KEYBOARD)
            if (in->getchar == keyboard_getchar) {
                unsigned scan = i8042_peek_data_ps2(), key;
                if (scan == 0x39 && (keyboard_getmodifier() & KB_MOD_CTRL)) {
                    keyboard_get_scancode();        /* 驅動程式會把 Ctrl+Space 變成 0 / the driver loses it */
                    key = 0;
                } else key = (unsigned) keyboard_getchar();
                kbd_key((int) key, (unsigned) keyboard_getmodifier(), scan);
                continue;
            }
#endif
            {
                int key = in->getchar();
                unsigned mod = 0;
#if CONFIG(LP_USB_HID)
                if (in->input_type == CONSOLE_INPUT_TYPE_USB) mod = (unsigned) usbhid_getmodifiers();
#endif
                kbd_key(key, mod, 0);
            }
        }
    }
    if (D.qh != D.qt) bar_hide(0);
    else if (D.dirty) bar_show();
}

/* 我們登錄的輸入驅動程式 / the input driver we register */
static int drv_havekey(void) { poll(); return D.qh != D.qt; }

static int drv_getchar(void)
{
    int k;
    while (!drv_havekey()) {
#if CONFIG(LP_USB)
        usb_poll();
#endif
    }
    k = D.q[D.qh];
    D.qh = (D.qh + 1) % QMAX;
    return k;
}

static struct console_input_driver drv = {
    .havekey = drv_havekey,
    .getchar = drv_getchar,
    .input_type = CONSOLE_INPUT_TYPE_UNKNOWN,
};

int dimelp_on(void)
{
    if (!D.ctx || !dime_engine_count(D.ctx)) return DIME_E_NOTARGET;
    if (D.on) return 0;
    D.on = 1;
    D.nin = 0;
    D.qh = D.qt = 0;
    adopt();
    return 0;
}

void dimelp_off(void)
{
    int i;
    if (!D.on) return;
    dimelp_bar_hide();
    adopt();
    console_in = NULL;
    for (i = D.nin - 1; i >= 0; i--) { D.in[i]->next = console_in; console_in = D.in[i]; }
    D.on = D.nin = 0;
}

/* ==================== 行輸入 / line input ==================== */

/* 兩種輸出各有自己的寬度，所以各自計算折行 / each output wraps at its own width */
struct edev { int video, w, x0; u32 under; };       /* under：影像游標底下的字 / character under our block cursor */

/* 以下是 dimelp_readline 的行編輯；一個字在這個裝置佔幾格 / line editing for dimelp_readline from here on; cells a character takes on this device */
static int ewid(const struct edev *d, u32 c) { return d->video && dtre_on() ? dtre_lp_width(c) : cwid(c); }

/* 從起點排 n 個字後游標在哪裡 / where the cursor ends up after n characters */
static void walk(const struct edev *d, const u32 *s, int n, int *x, int *y)
{
    int i;
    *x = d->x0 % d->w; *y = 0;
    for (i = 0; i < n; i++) {
        int cw = ewid(d, s[i]);
        if (*x + cw > d->w) { *x = 0; ++*y; }
        *x += cw;
    }
}

/* 游標從第 fy 列移到 (tx, ty) / move the cursor from row fy to (tx, ty) */
static void dev_move(const struct edev *d, int fy, int tx, int ty)
{
#if VID
    if (d->video) {
        unsigned int cx, cy;
        vid_getcur(&cx, &cy);
        vid_setcur((unsigned) tx, (int) cy + ty - fy < 0 ? 0 : cy + ty - fy);
        return;
    }
#endif
#if SER
    {
        char b[24];
        serial_putchar('\r');
        if (ty != fy) { snprintf(b, sizeof b, "\033[%d%c", ty > fy ? ty - fy : fy - ty, ty > fy ? 'B' : 'A'); ser_puts(b); }
        if (tx) { snprintf(b, sizeof b, "\033[%dC", tx); ser_puts(b); }
    }
#endif
}

/* 輸出一個字 / output one character */
static void dev_put(const struct edev *d, u32 c)
{
#if VID
    if (d->video) { vid_put(c); return; }
#endif
#if SER
    ser_put(c);
#endif
}

/* 從第 from 個字重畫到底，多擦 old 格，游標停在 pos。*cy 是游標目前在第幾列（相對於提示那一列）
   redraw from character `from`, blank up to the old end, park the cursor at pos */
static void redraw(struct edev *d, const u32 *s, int n, int from, int pos, int oldend, int *cy, int cursor)
{
    int k, x, y, tx, ty;
#if VID
    if (d->video && d->under) {                     /* 先擦掉舊游標 / remove the old cursor */
        unsigned int cx, cyy, en;
        video_console_get_cursor(&cx, &cyy, &en);
        fb_glyph((int) cyy, (int) cx, d->under, 0x07);
        d->under = 0;
    }
#endif
    walk(d, s, from, &x, &y);
    dev_move(d, *cy, x, y);
    for (k = from; k < n || y * d->w + x < oldend; k++) {
        u32 c = k < n ? s[k] : ' ';
        if (x + ewid(d, c) > d->w) {
            while (x < d->w) { dev_put(d, ' '); x++; }
            dev_put(d, '\n');
            x = 0; y++;
        }
        dev_put(d, c);
        x += ewid(d, c);
    }
    walk(d, s, pos, &tx, &ty);
    dev_move(d, y, tx, ty);
    *cy = ty;
#if VID
    if (d->video && dtre_on()) dtre_lp_cursor(cursor);
    else if (d->video && cursor) {                       /* 自己畫反白的游標，整個漢字一起反白 / our own block cursor */
        unsigned int cx, cyy, en;
        video_console_get_cursor(&cx, &cyy, &en);
        d->under = pos < n && tx + cwid(s[pos]) <= d->w ? s[pos] : ' ';
        fb_glyph((int) cyy, (int) cx, d->under, 0x70);
    }
#endif
}

/* UTF-8 字串解成 UTF-32，控制字元略過 / decode a UTF-8 string, skipping control characters */
static int utf8_to_32(const char *p, u32 *s, int max)
{
    u32 acc = 0, c;
    int need = 0, n = 0;
    for (; *p && n < max; p++) if (dec8((u8) *p, &acc, &need, &c) && c >= 0x20 && c != 0x7F) s[n++] = c;
    return n;
}

char *dimelp_readline(const char *prompt, char *buf, int len)
{
    struct edev dv[2] = { { 0 }, { 0 } };
    int cy[2] = { 0, 0 }, oldend[2], nd = 0, i, n, pos, bytes, pw = 0, need = 0, esc = 0, ok = 0, num = 0;
    u32 *s, *ps, acc = 0, c;
    if (len < 2 || !(s = malloc((size_t) len * sizeof *s))) return NULL;
    if (prompt) {
        bar_hide(0);
        printf("%s", prompt);
        ps = malloc((strlen(prompt) + 1) * sizeof *ps);
        if (ps) { n = utf8_to_32(prompt, ps, (int) strlen(prompt)); while (n--) pw += cwid(ps[n]); free(ps); }
    }
#if VID
    if (vid_ok()) {
        unsigned int cx, cyy;
        vid_getcur(&cx, &cyy);
        if (!dtre_on()) video_console_cursor_enable(0);
        dv[nd].video = 1; dv[nd].w = vid_cols - 1; dv[nd++].x0 = (int) cx;
    }
#endif
#if SER
    if (ser_ok()) { dv[nd].video = 0; dv[nd].w = D.scols - 1; dv[nd++].x0 = pw; }
#endif
    n = pos = utf8_to_32(buf, s, len - 1);
    for (i = 0; i < nd; i++) redraw(&dv[i], s, n, 0, pos, 0, &cy[i], 1);

    for (;;) {
        int k = getchar(), from = pos, x, y;
        /* 序列埠沒被輸入法用掉的方向鍵是原始的 Esc 序列 / raw escape sequences from the serial port */
        if (esc) {
            if (esc == 1) {
                if (k == '[' || k == 'O') { esc = 2; num = 0; continue; }
                esc = 0;
            } else {
                if (k >= '0' && k <= '9') { num = num * 10 + k - '0'; continue; }
                if (k == ';') continue;
                esc = 0;
                k = k == 'D' ? KEY_LEFT : k == 'C' ? KEY_RIGHT : k == 'H' ? KEY_HOME : k == 'F' ? KEY_END :
                    k == '~' ? (num == 3 ? KEY_DC : num == 1 || num == 7 ? KEY_HOME : num == 4 || num == 8 ? KEY_END : 0) : 0;
            }
        } else if (k == 0x1B) {
            int ms = 0;                             /* 後面沒有緊跟著位元組就是單獨的 Esc / alone = cancel */
            while (ms < 40 && !havekey()) { mdelay(1); ms++; }
            if (ms >= 40) break;
            esc = 1;
            continue;
        }
        if (k == '\r' || k == '\n' || k == KEY_ENTER) { ok = 1; break; }
        for (i = 0; i < nd; i++) { walk(&dv[i], s, n, &x, &y); oldend[i] = y * dv[i].w + x; }
        switch (k) {
        case KEY_LEFT:  case 'B' & 31: if (pos) pos--; break;
        case KEY_RIGHT: case 'F' & 31: if (pos < n) pos++; break;
        case KEY_HOME:  case 'A' & 31: pos = 0; break;
        case KEY_END:   case 'E' & 31: pos = n; break;
        case 'K' & 31: n = pos; break;
        case 'U' & 31: memmove(s, s + pos, (size_t) (n - pos) * sizeof *s); n -= pos; pos = 0; break;
        case '\b': case 0x7F: case KEY_BACKSPACE:
            if (!pos) break;
            pos--;
            /* 接著往下執行 / fall through */
        case KEY_DC: case 'D' & 31:
            if (pos < n) { memmove(s + pos, s + pos + 1, (size_t) (n - pos - 1) * sizeof *s); n--; }
            break;
        default:
            if (k < 0x20 || k > 0xFF || !dec8((u8) k, &acc, &need, &c)) continue;
            for (bytes = 0, i = 0; i < n; i++) { char t[4]; bytes += enc8(s[i], t); }
            { char t[4]; if (bytes + enc8(c, t) >= len) break; }
            memmove(s + pos + 1, s + pos, (size_t) (n - pos) * sizeof *s);
            s[pos++] = c; n++;
        }
        if (pos < from) from = pos;
        bar_hide(0);
        for (i = 0; i < nd; i++) redraw(&dv[i], s, n, from, pos, oldend[i], &cy[i], 1);
    }
    dimelp_bar_hide();
    for (i = 0; i < nd; i++) redraw(&dv[i], s, n, pos, n, 0, &cy[i], 0);    /* 擦掉游標，停在行尾 / drop the cursor */
    printf("\n");
#if VID
    if (dtre_on()) dtre_lp_cursor(1);
    else video_console_cursor_enable(1);
#endif
    if (ok) {
        for (bytes = 0, i = 0; i < n; i++) bytes += enc8(s[i], buf + bytes);
        buf[bytes] = 0;
    }
    free(s);
    return ok ? buf : NULL;
}
