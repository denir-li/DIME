/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dosinit.c - DOSIME 3 載入程式 / load-time part
 *
 * 編譯到 INIT_TEXT（wcc -nt=INIT_TEXT -nc=INIT），常駐時整個丟掉；可以呼叫 DOS 檔案功能。
 * 由 DOSIME 2.3 的 init.c 修改：字表一律是 DIME 格式（.DTB），依表頭決定用途，
 * 由 dime_attach 掛上；輸出編碼表依顯示層的 code page 選擇。
 * Compiled into INIT_TEXT (wcc -nt=INIT_TEXT -nc=INIT) and dropped when going resident, so it may use DOS
 * file functions.  Adapted from DOSIME 2.3: every table is now in DIME format, dime_attach decides its use from
 * the header, and the encoder table follows the display's code page.
 *
 *   DOSIME [/N] [/A] [/K0|/K1|/K2] [/M] [/T] [/E0] [/W] [表格.DTB ...]      載入（不加 /N 會先載入 PHRASE.DTB、ASSOC.DTB）/ load; without /N those two come first
 *   DOSIME /S                                       學習表存到 DIME.USR / save the user dictionary
 *   DOSIME /U                                       存檔並卸載 / save and unload
 * 檔案都放在 DOSIME.COM 所在的目錄；輸出編碼表依顯示層的 code page 命名：CP950.DTB、
 * CP936.DTB、CP932.DTB、CP949.DTB、CP5773.DTB（tools/dimec.py codepage 產生）。
 * All files live in the directory of DOSIME.COM; encoder tables are named after the code page.
 * ========================================================================== */
#include "dime.h"
#include "doskey.h"
#include "dosdos.h"

u16  dos_int21(u16 ax, u16 dx, u16 bx, u16 cx);
#pragma aux dos_int21 __parm [__ax] [__dx] [__bx] [__cx] __value [__ax] \
    __modify [__ax __bx __cx __dx __si __di __es]
u16  bios_int(u16 intno, u16 ax, u16 bx, u16 cx);
#pragma aux bios_int __parm [__ax] [__dx] [__bx] [__cx] __value [__ax] \
    __modify [__ax __bx __cx __dx __es]
u16  dos_write_far(u16 h, u16 seg, u16 off, u16 n);
#pragma aux dos_write_far __parm [__ax] [__dx] [__bx] [__cx] __value [__ax] \
    __modify [__ax __bx __cx __dx]
u16  getds(void);
#pragma aux getds = "mov ax,ds" __value [__ax]
void dos_free(u16 seg);
#pragma aux dos_free __parm [__ax] __modify [__ax]
void dos_keep(u16 paras);
#pragma aux dos_keep __parm [__ax] __aborts
void dos_exit(u16 code);
#pragma aux dos_exit __parm [__ax] __aborts

extern u16 dos_err, r_bx, r_cx, r_dx, r_es, r_di;
extern char msg_hello[], msg_inst[], msg_disp[], msg_text[], msg_win[], msg_ok[], msg_ok2[],
            msg_xms[], msg_open[], msg_bad[], msg_xalloc[], msg_usr[], msg_cp[], msg_saved[],
            msg_nosv[], msg_notin[], msg_cant[], msg_unl[], msg_tab[], msg_tabfull[], msg_noeng[],
            msg_conv[], msg_asc[];
extern char path[128], tpath[6][128];
extern u8   iobuf[4096];
extern dime_bool can_out(void *user, dime_char32 c);     /* dosres.c：顯示層的編碼表有沒有這個字 / can the display show it? */
extern u16  new16_off, new10_off;

#define FAIL 0xFFFFu
/* DOS 功能的簡單包裝；失敗時檔案代碼或長度是 FAIL / thin wrappers over DOS; FAIL signals an error */
static void print(const char *s) { dos_int21(0x0900, (u16)s, 0, 0); }
static void die(const char *s)   { print(s); dos_exit(1); }
static u16  f_open(const char *p) { return dos_int21(0x3D00, (u16)p, 0, 0); }
static u16  f_create(const char *p) { return dos_int21(0x3C00, (u16)p, 0, 0); }
static u16  f_read(u16 h, void *b, u16 n) { return dos_int21(0x3F00, (u16)b, h, n); }
static void f_close(u16 h) { dos_int21(0x3E00, 0, h, 0); }
static u32  f_size(u16 h)
{
    u16 lo = dos_int21(0x4202, 0, h, 0);         /* 到檔尾：DX:AX = 大小 / seek to end */
    u16 hi = r_dx;
    dos_int21(0x4200, 0, h, 0);
    return ((u32)hi << 16) | lo;
}

/* 印出路徑（$ 結尾的訊息後面接檔名）/ print a path after a message */
static void print_path(const char *msg, const char *p)
{
    static char nl[] = "\r\n$";
    char b[2];
    print(msg);
    b[1] = '$';
    while (*p) { b[0] = *p++; print(b); }
    print(nl);
}

/* 程式所在目錄 + name -> dst / this program's directory + name */
static void mkpath(char *dst, const char *name)
{
    const char __far *e = (const char __far *)MKFP(*(u16 *)0x2C, 0);
    char *d = dst, *dir = dst;
    while (e[0] || e[1]) e++;
    e += 4;
    while ((*d = *e++) != 0) {
        d++;
        if (d[-1] == '\\' || d[-1] == ':') dir = d;
    }
    d = dir;
    while ((*d++ = *name++) != 0)
        ;
}

/* 整個檔案搬進新配置的 XMS；回傳 handle，失敗回傳 0。多配 1 KB，讀過檔尾一點點也安全。
   Copy a whole file into freshly allocated XMS; returns the handle or 0. */
static u16 file_to_xms(const char *p, int quiet)
{
    u16 fh = f_open(p), h, n;
    u32 r, size, dst = 0;
    if (fh == FAIL) { if (!quiet) print_path(msg_open, p); return 0; }
    size = f_size(fh);
    r = xms_call(0x0900, (u16)((size + 2047) >> 10));
    if ((u16)r != 1) { f_close(fh); die(msg_xalloc); }
    h = (u16)(r >> 16);
    while ((n = f_read(fh, iobuf, sizeof iobuf)) != FAIL && n) {
        xmove.len = (n + 1) & ~1u;
        xmove.sh = 0;
        xmove.so = ((u32)pspseg << 16) | (u16)iobuf;
        xmove.dh = h;
        xmove.dofs = dst;
        xms_move(&xmove);
        dst += xmove.len;
    }
    f_close(fh);
    return h;
}

/* 字表掛進 DIME / attach a table */
static int attach(const char *p, int quiet)
{
    u16 h = file_to_xms(p, quiet);
    int r;
    if (!h) return -1;
    if (nxhdl >= DIME_MAX_TABLES) { xms_call(0x0A00, h); print(msg_tabfull); return -1; }
    r = dime_attach(ctx, h);
    if (r < 0) { xms_call(0x0A00, h); print_path(msg_bad, p); return -1; }
    xhdl[nxhdl++] = h;
    return r;
}

/* ---- 學習表 DIME.USR / user dictionary ---- */
static u16 installed(void) { return bios_int(0x16, 0x4449, 0, 0) == 0x6469; }

/* 透過常駐程式的 API 分段讀出學習表，寫進 DIME.USR；沒有東西就不建檔
   Read the user dictionary from the resident part in pieces and write DIME.USR; no file if it is empty */
static void save_usr(void)
{
    u16 h = FAIL, n, off = 0, seg, ofs;
    mkpath(path, "DIME.USR");
    for (;;) {
        bios_int(0x16, 0x4449, '?' << 8 | 'R', off);   /* NASM 的 'R?' / as NASM 'R?' */
        n = r_cx; seg = r_es; ofs = r_di;              /* 先存起來：DOS 呼叫會改 r_es / keep them: DOS calls change r_es */
        if (!n) break;
        if (h == FAIL) {
            h = f_create(path);
            if (h == FAIL) { print(msg_nosv); return; }
        }
        dos_write_far(h, seg, ofs, n);
        off += n;
    }
    if (h != FAIL) { f_close(h); print(msg_saved); }
}

/* 有 DIME.USR 就載入 / load DIME.USR if there is one */
static void load_usr(void)
{
    u16 h, n;
    u32 off = 0;
    mkpath(path, "DIME.USR");
    h = f_open(path);
    if (h == FAIL) return;
    while ((n = f_read(h, iobuf, sizeof iobuf)) != FAIL && n) {
        dime_userdict_write(ctx, off, iobuf, n);
        off += n;
    }
    f_close(h);
    if (dime_userdict_end(ctx) == DIME_OK) print(msg_usr);
}

/* /U：存檔後卸載；/S：只存檔 / /U saves and unloads, /S only saves */
static void cmd_unload(void)
{
    if (!installed()) die(msg_notin);
    save_usr();
    if (bios_int(0x16, 0x4449, '?' << 8 | 'U', 0) != 0) die(msg_cant);
    dos_free(r_es);
    print(msg_unl);
    dos_exit(0);
}

static void cmd_save(void)
{
    if (!installed()) die(msg_notin);
    save_usr();
    dos_exit(0);
}

/* 字串複製（不連結 C 函式庫）/ string copy; no C library is linked */
static void strcpy_(char *d, const char *s) { while ((*d++ = *s++) != 0) ; }

/* ---- 主程式 / main ---- */
void init_main(void)
{
    const u8 *s = (const u8 *)0x81;
    u16 cp = 0, nt = 0, k, phrase = 1, selmode = 0, bpmflay = 0, mark = 0, togmask = 0x04;
    const char *cpfile;
    static char cpname[16] = "CP";

    pspseg = getds();
    print(msg_hello);
    res_init();

    /* 1. 參數 / options */
    for (;;) {
        u8 c = *s++;
        if (c == ' ' || c == '\t') continue;
        if (c == '\r' || c == 0) break;
        if (c == '/') {
            c = *s++ | 0x20;
            if (c == 'u') cmd_unload();
            else if (c == 's') cmd_save();
            else if (c == 'w') winmode = 2;
            else if (c == 't') togmask = 0x03;
            else if (c == 'n') phrase = 0;
            else if (c == 'e' && *s == '0') { wholech = 0; s++; }      /* 不做整字編輯 / no whole-character editing */
            else if (c == 'a') selmode = 1;
            else if (c == 'm') { mark = 1; if (*s == '2') { mark = 2; s++; } }   /* 右端標記 /M【祐】、/M2 [祐] / mark at the right end */
            else if (c == 'k' && *s >= '0' && *s <= '2') bpmflay = (u16)(*s++ - '0');   /* 0 大千、1 倚天 26、2 許氏 / Bopomofo layout */
            continue;
        }
        {   char *d = tpath[nt < 6 ? nt : 5];
            s--;
            while (*s > ' ') *d++ = *s++;
            *d = 0;
            if (nt < 6) nt++; else print(msg_tabfull);
        }
    }
    if (installed()) die(msg_inst);

    /* 2. 顯示層 / display */
    if (!winmode && bios_int(0x10, 0xB5D0, 0, 0) == 0xD0B5) {
        if (r_cx < 26) die(msg_disp);
        cp = r_bx >= 0x0200 ? r_dx : 950;
        tseg = r_es;
    } else {
        if (!winmode && !(bios_int(0x2F, 0x1600, 0, 0) & 0x7F)) {
            r_bx = 0;
            dos_int21(0x3306, 0, 0, 0);
            if (r_bx != 0x3205) die(msg_disp);
        }
        winmode = 1;
        if (!textok()) die(msg_text);
        tseg = 0xB800;
        cp = 950;                           /* 中文 Windows 的 DOS 視窗 / Chinese Windows */
        outb(0x3D4, 0x09); crtc09 = inb(0x3D5);
        outb(0x3D4, 0x12); crtc12 = inb(0x3D5);
    }

    /* 3. XMS、ctx、編碼表 / XMS, context, encoder table */
    if ((u8)bios_int(0x2F, 0x4300, 0, 0) != 0x80) die(msg_xms);
    bios_int(0x2F, 0x4310, 0, 0);
    xmsdrv = ((u32)r_es << 16) | r_bx;
    if (dime_ctx_size() > DOS_CTX_BYTES) die(msg_xalloc);
    ctx = dime_init(ctxmem, DOS_CTX_BYTES, &env);
    if (cp == CP_UTF8) { utf8 = 1; cphdl = 0; }
    else {
    {   /* 編碼表 CP<code page>.DTB，例如 CP950.DTB / encoder table named by code page */
        char *d = cpname + 2;
        u16 v = cp, div = 10000;
        while (div > v && div > 1) div /= 10;
        for (; div; div /= 10) { *d++ = (char)('0' + v / div); v %= div; }
        *d++ = '.'; *d++ = 'D'; *d++ = 'T'; *d++ = 'B'; *d = 0;
        cpfile = cpname;
    }
    mkpath(path, cpfile);
    cphdl = file_to_xms(path, 1);
    if (!cphdl) { print_path(msg_cp, path); dos_exit(1); }
    {
        u8 h[24];
        xmove.len = 24; xmove.sh = cphdl; xmove.so = 0; xmove.dh = 0;
        xmove.dofs = ((u32)pspseg << 16) | (u16)h;
        xms_move(&xmove);
        if (h[0] != 'D' || h[4] != 5) die(msg_cp);
        cpbig = h[6];
        cpn = cpbig ? ((u32)h[16] << 24 | (u32)h[17] << 16 | (u16)(h[18] << 8 | h[19]))
                    : ((u32)h[19] << 24 | (u32)h[18] << 16 | (u16)(h[17] << 8 | h[16]));
    }
    }

    /* 4. 字表：注音詞庫與聯想詞在前，再來是參數裡的表格（依序）
          Tables: phrases and associations first, then those named on the command line in order */
    if (phrase) {
        mkpath(path, "PHRASE.DTB");
        if (attach(path, 0) < 0) dos_exit(1);
        mkpath(path, "ASSOC.DTB");
        if (attach(path, 1) >= 0) print(msg_asc);
        load_usr();
    }
    for (k = 0; k < nt; k++) {
        strcpy_(path, tpath[k]);
        if (attach(path, 0) >= 0) print(msg_tab);
    }
    if (!dime_engine_count(ctx)) die(msg_noeng);

    dos_ime_init(&dos, ctx);
    dos.togmask = (u8)togmask;
    dos.big5ui = (u8)((cp == 950 || utf8) && phrase);
    if (selmode) dos_ime_set_asdf(&dos);
    dos_ime_set_layout(&dos, (u8)bpmflay);
    dos_ime_set_mark(&dos, mark, can_out, 0);
    dos_free(*(u16 *)0x2C);
    *(u16 *)0x2C = 0;

    /* 5. 攔中斷並常駐 / hook and go resident */
    dos_int21(0x3516, 0, 0, 0);
    old16 = ((u32)r_es << 16) | r_bx;
    dos_int21(0x2516, (u16)&new16_off, 0, 0);
    if (winmode) {
        dos_int21(0x3510, 0, 0, 0);
        old10 = ((u32)r_es << 16) | r_bx;
        dos_int21(0x2510, (u16)&new10_off, 0, 0);
        print(msg_win);
    }
    draw_bar();
    print(togmask == 0x04 ? msg_ok : msg_ok2);
    /* 只保留 ctx 用到的部分：沒載入的引擎不佔記憶體 / keep only what the context uses */
    dos_keep((u16)(((u16)ctxmem + (u16)dime_mem_used(ctx) + 15) >> 4));
}
