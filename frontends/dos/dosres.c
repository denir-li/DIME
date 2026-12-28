/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dosres.c - DOSIME 3 常駐部分：DIME 的 DOS 轉接層
 *            resident part of DOSIME 3: the DOS adapter for DIME
 *
 * start.asm 的中斷進入點切換堆疊後呼叫 c_read()／c_peek()。這裡提供 DIME 需要的
 * 兩個回呼（read：從 XMS 讀字表；can_output：顯示層的編碼表裡有沒有這個字），把按鍵
 * 交給 doskey.c，送出的 UTF-32 字用編碼表轉成 Big5／GB2312／Shift_JIS／EUC-KR 位元組，
 * 並畫第 26 列。
 * The interrupt entries call c_read()/c_peek().  This file supplies the two
 * DIME callbacks (table reads from XMS, can_output via the encoder
 * table), feeds keys through doskey.c, encodes committed text for the
 * display's code page and draws row 26.
 *
 * 編譯 / build: OpenWatcom wcc -ms -zdp -zl -s，與 DOSIME 2.3 相同：全部在同一個段，
 * 一般指標都是 near；只有文字頁、BIOS 資料區、中斷向量表用 far 指標。
 * ========================================================================== */
#include "dime.h"
#include "doskey.h"
#include "dosdos.h"

/* ============================ 常駐資料 / resident data ===================== */
u16  tseg, cphdl;                           /* 文字頁段、編碼表的 XMS handle */
u32  cpn;                                   /* 編碼表筆數 / encoder entries */
u8   cpbig, winmode, crtc09, crtc12, utf8;
u16  xhdl[DIME_MAX_TABLES];                 /* 掛上的字表（table 編號 = XMS handle）*/
u8   nxhdl;
XMove xmove;
dime_env env;
dos_ime dos;
dime_ctx *ctx;
u8   ubuf[128];                             /* 學習表分段讀取 / user dictionary chunk */

static u16 pend; static u8 pendv;           /* 放回去的原始鍵 / key put back */
static u16 qhead, qtail; static u8 q[QSIZE];/* 輸出佇列（位元組）/ output queue */
static u8  odd[2];

/* ============================ XMS 讀取 / XMS reads ========================= */
static void xmove_to(u16 h, u32 off, u16 n, void *dst)
{
    xmove.len  = n;
    xmove.sh   = h;
    xmove.so   = off;
    xmove.dh   = 0;
    xmove.dofs = ((u32)pspseg << 16) | (u16)dst;
    xms_move(&xmove);
}

/* XMS 搬移長度必須是偶數：奇數長度的最後一個位元組另外搬兩個再取一個，
   不會寫到 dst 之外。Lengths must be even: the odd last byte goes through odd[]. */
static int x_read(void *user, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    (void)user;
    if (len & ~1u) xmove_to(t, off, (u16)(len & ~1u), dst);
    if (len & 1) {
        xmove_to(t, off + (len & ~1u), 2, odd);
        ((u8 *)dst)[len - 1] = odd[0];
    }
    return 0;
}

/* 編碼表：(u32 碼位, u16 本地碼) 依碼位排序，二分搜尋；找不到回傳 0。
   Encoder table of (u32 code point, u16 local code) sorted by code point: binary search, 0 if absent. */
static u16 encode(dime_char32 c)
{
    u32 lo = 0, hi = cpn;
    u8 e[6];
    if (c < 0x80) return (u16)c;
    if (utf8) return c < 0x10000UL ? (u16)c : 0;
    while (lo < hi) {
        u32 mid = (lo + hi) >> 1, v;
        xmove_to(cphdl, 64 + (mid << 2) + (mid << 1), 6, e);   /* mid x 6，不用 32 位元乘法 */
        v = cpbig ? ((u32)e[0] << 24 | (u32)e[1] << 16 | (u16)(e[2] << 8 | e[3]))
                  : ((u32)e[3] << 24 | (u32)e[2] << 16 | (u16)(e[1] << 8 | e[0]));
        if (v == c) return cpbig ? (u16)(e[4] << 8 | e[5]) : (u16)(e[5] << 8 | e[4]);
        if (v < c) lo = mid + 1; else hi = mid;
    }
    return 0;
}

/* 核心的 can_output 回呼 / the core's can_output callback */
dime_bool can_out(void *user, dime_char32 c)
{
    (void)user;
    return encode(c) != 0;
}

/* ============================ 輸出佇列 / output queue ======================= */
static void enq(u8 c)
{
    u16 t = (qtail + 1) & (QSIZE - 1);
    if (t == qhead) return;
    q[qtail] = c; qtail = t;
}

/* 一個字換成顯示層的編碼（UTF-8 或字碼頁）排進輸出佇列；沒有的字送「?」
   Queue one character in the display's encoding, UTF-8 or a code page; '?' if it has none */
static void enq_char(dime_char32 c)
{
    u16 b = encode(c);
    if (utf8 && c >= 0x80) {
        if (c >= 0x10000UL) { enq((u8)(0xF0 | (u8)(c >> 18))); enq((u8)(0x80 | ((u8)(c >> 12) & 0x3F))); }
        else if (b >= 0x800) enq((u8)(0xE0 | b >> 12));
        else { enq((u8)(0xC0 | b >> 6)); enq((u8)(0x80 | (b & 0x3F))); return; }
        if (c < 0x10000UL) enq((u8)(0x80 | (b >> 6 & 0x3F)));
        else enq((u8)(0x80 | ((u8)(c >> 6) & 0x3F)));
        enq((u8)(0x80 | ((u8)c & 0x3F)));
        return;
    }
    if (!b) b = '?';
    if (b > 0xFF) enq((u8)(b >> 8));
    enq((u8)b);
}

/* 畫一個字到第 26 列，回傳下一格。UTF-8 時一個全形字佔兩格，放 UTF-16 的高、低位元組，
   屬性第 7 位元當記號（DTRE 的約定）。
   One character of row 26.  With UTF-8 a wide character still takes two cells, holding the
   high and low byte of its UTF-16 code, flagged by attribute bit 7 (DTRE's convention). */
static u16 __far *put_bar(u16 __far *p, dime_char32 c, u8 attr)
{
    u16 b = encode(c), a = (u16)attr << 8;
    if (!b) b = '?';
    if (utf8 && b >= 0x80) a |= 0x8000;
    if (b > 0xFF || (utf8 && b >= 0x80)) *p++ = a | (u8)(b >> 8);
    *p++ = a | (u8)b;
    return p;
}

/* ============================ 第 26 列 / row 26 ============================ */
int textok(void)
{
    u8 m = BDA8(0x49);
    return (m == 2 || m == 3) && BDA16(0x4A) == 80 && BDA8(0x84) == 24;
}

/* Windows 模式：設 CRTC 讓畫面多出第 26 列（字高 15 線）/ Windows mode: program the CRTC for a 26th row, 15 lines per character */
static void set26(void)
{
    u8 v;
    outb(0x3D4, 0x09);
    v = inb(0x3D5);
    outb(0x3D5, (v & 0xE0) | 0x0E);
    outw(0x3D4, 0x8512);
}

/* 把組字列寫進顯示記憶體第 26 列 / write the composition line to row 26 of video memory */
void draw_bar(void)
{
    static dime_char32 cells[DOS_BARCELLS];
    static u8 attr[DOS_BARCELLS];
    u16 __far *p, __far *end;
    u16 n, k;
    if (winmode) {
        if (!textok()) return;
        set26();
    }
    p = (u16 __far *)MKFP(tseg, BAR);
    end = p + BARCELLS;
    n = dos_bar(&dos, cells, attr);
    for (k = 0; k < n && p < end; k++) {
        if (cells[k] >= 0x80 && p + 2 > end) break;
        p = put_bar(p, cells[k], attr[k]);
    }
    if (dos.markcells) {                            /* 右端標記（/M）/ right-end mark */
        const dime_char32 *m;
        u8 mn = dos_ime_mark(&dos, &m), i;
        while (p < end - dos.markcells) *p++ = (DOS_A_BAR << 8) | ' ';
        for (i = 0; i < mn; i++) p = put_bar(p, m[i], DOS_A_MARK);
    }
    while (p < end) *p++ = (DOS_A_BAR << 8) | ' ';
}

/* ============================ 按鍵 / keys ================================== */
/* 回傳 1 = 輸入法用掉了；送出的字先放進佇列，沒用掉的鍵放在 pend。
   Returns 1 if the key was used.  Committed text is queued first; an unused key waits in pend. */
static int process_key(u16 ax)
{
    u16 r = dos_key(&dos, ax, BDA8(0x17));
    dime_char32 buf[16];
    u16 n, k;
    while ((n = dime_take_commit(ctx, buf, 16)) != 0)
        for (k = 0; k < n; k++) enq_char(buf[k]);
    draw_bar();
    if (r & DIME_R_CONSUMED) return 1;
    if (qhead != qtail) { pend = ax; pendv = 1; return 1; }   /* 字先送，鍵排在後面 / text first, then the key */
    return 0;
}

/* ---------------- 整字編輯 / whole-character editing ------------------------
 * UTF-8 的字佔 2～4 個位元組，DOS 的程式卻一次只刪一個、只移一格。所以看文字頁上游標旁的字
 * 有幾個位元組，就把 Backspace、Delete、左右鍵送幾次。補送前先看程式做了什麼，畫面確實變了
 * 一個位元組才繼續：一次就跳過整個字，表示它懂 UTF-8；什麼都沒變，表示按鍵另有用途（刪除選取的
 * 區塊、選單）。閒著才重畫的程式，先告訴它沒有鍵，等它畫好。
 * A UTF-8 character is 2 to 4 bytes, but DOS programs delete and move by one.  The key is sent
 * once per byte of the character next to the cursor, but only while the screen shows that the
 * program works by bytes.  If it passed the whole character, it knows UTF-8; if nothing changed,
 * the key meant something else (deleting a block, a menu).  Programs that redraw only when idle
 * are told there is no key until they have. */
#define SC_BS    0x0E
#define SC_LEFT  0x4B
#define SC_RIGHT 0x4D
#define SC_DEL   0x53
#define CONT(c)  (((c) & 0xC0) == 0x80)
u8 wholech = 1;                             /* /E0 關閉 / turns it off */
static u16 repk, reppos, repcell, reptick;  /* 補送的鍵、第一次按下時的游標、字的位置、時間 / key, cursor, character, time */
static u8  repn, repsent, repch[4];         /* 還要送幾次、送過幾次、原來的字 / left, sent, the character */
static u8  repedge;                         /* 左邊看不到完整的字 / no whole character is visible on the left */

/* BIOS 記錄的游標在第幾格 / cell number of the BIOS cursor */
static u16 curcell(void) { return (u16)(BDA8(0x51) * 80 + BDA8(0x50)); }
#define CELL(i) (*(u8 __far *)MKFP(tseg, (u16)(i) << 1))

/* UTF-8 整字編輯：按下 Backspace、Delete、左右鍵時，看游標旁的字有幾個位元組，記下還要補送幾次。傳回原按鍵。
   Whole-character editing in UTF-8: for Backspace, Delete, Left and Right, see how many bytes the character
   next to the cursor has and note how many repeats are due.  Returns the key itself. */
static u16 rep_begin(u16 ax)
{
    u8 sc = (u8)(ax >> 8), al = (u8)ax, n = 0, k, i;
    u16 pos;
    repn = 0;
    if (!utf8 || !wholech) return ax;
    if (sc == SC_BS) {                      /* Shift+Backspace 只刪一個位元組 / deletes one byte */
        if (al != 8 || (BDA8(0x17) & 3)) return ax;
    } else if (sc == SC_DEL && (BDA8(0x17) & 3)) {      /* Shift+Delete 是剪下 / is Cut */
        return ax;
    } else if ((sc != SC_LEFT && sc != SC_RIGHT && sc != SC_DEL) || (al != 0 && al != 0xE0)) return ax;
    if (BDA8(0x61) & 0x20) return ax;       /* 游標隱藏：多半是選單，不是在編輯 / hidden cursor: a menu, not an editor */
    if (!textok() || BDA8(0x62) || BDA8(0x51) > 24 || BDA8(0x50) > 79) return ax;
    reppos = pos = curcell();
    if (sc == SC_BS || sc == SC_LEFT) {     /* 往左找字的開頭 / back to the start of the character */
        do {
            if (!pos || ++n > 4) break;
            pos--;
        } while (CONT(CELL(pos)));
    }
    k = CELL(pos);
    k = k >= 0xF5 ? 1 : k >= 0xF0 ? 4 : k >= 0xE0 ? 3 : k >= 0xC2 ? 2 : 1;
    repedge = 0;
    if (sc == SC_BS || sc == SC_LEFT) {
        for (i = 1; i < k; i++) if (!CONT(CELL(pos + i))) k = 1;    /* 不完整 / incomplete */
        if (k != n || k == 1) {             /* 游標在字的中間，或字在視窗外 / inside, or beyond the window */
            if (sc == SC_BS) return ax;
            repedge = 1; pos = reppos; k = 4;
        }
    }
    if (k == 1) return ax;                  /* 右邊的字可能被視窗切掉一半，照樣補送，由 rep_due 判斷 / may be cut by the window; let rep_due decide */
    for (i = 0; i < 4; i++) repch[i] = CELL(pos + i);
    repk = ax; repn = (u8)(k - 1); repsent = 1; repcell = pos; reptick = BDA16(0x6C);
    return ax;
}

/* 還要不要補送：0 不用、1 要、2 畫面還沒變。DOS 印字時也會偷看有沒有 Ctrl+C，那時游標正在重畫的
   地方，所以這裡只回答，真的來讀鍵時才放棄。
   Is a repeat still due: 0 no, 1 yes, 2 nothing has changed yet.  DOS also peeks for Ctrl+C while a
   program redraws and its cursor is elsewhere, so this only answers; the rest is dropped when a key
   is really read. */
static int rep_due(void)
{
    u8 sc = (u8)(repk >> 8), i, same = 1;
    u16 pos, d;
    if (!repn) return 0;
    pos = curcell();
    d = sc == SC_RIGHT ? pos - reppos : reppos - pos;   /* 往回走會變成很大的數 / the wrong way is huge */
    if (!d && repsent == 1) {
        for (i = 0; i <= repn; i++) if (CELL(repcell + i) != repch[i]) same = 0;
        if (same) return repedge ? 0 : 2;
    }
    if (sc == SC_BS) return d <= repsent;
    if (d > repsent || !CONT(CELL(pos))) return 0;      /* 一定要停在字的中間才繼續 / only from inside a character */
    if (sc == SC_DEL) return !d;
    if (repedge && repsent == 1)            /* 水平捲動了一格，或移到露出的後半個字上（不是直框線）/ scrolled by one, or now on the visible rest of a character */
        return d ? CELL(pos) != 0xB3 && CELL(pos) != 0xBA : CELL(pos + 1) == repch[0];
    return 1;
}

/* INT 16h 讀鍵：依序是補送的鍵、佇列裡的字、等著的鍵，最後才等鍵盤
   INT 16h read: repeats first, then queued text, then a waiting key, and only then the keyboard */
u16 c_read(u16 fn)
{
    u16 ax;
    for (;;) {
        if (rep_due() == 1) { repn--; repsent++; return repk; }
        repn = 0;
        if (qhead != qtail) { ax = q[qhead]; qhead = (qhead + 1) & (QSIZE - 1); return ax; }
        if (pendv) { pendv = 0; return rep_begin(pend); }
        ax = (u16)bios_key(fn & 0xFF00);
        if (!process_key(ax)) return rep_begin(ax);
    }
}

/* INT 16h 偷看：順序相同但不取走、不等待；高 16 位元非 0 = 有鍵
   INT 16h peek: the same order, removing nothing and never waiting; a nonzero high word means a key */
u32 c_peek(u16 fn)
{
    u16 ax;
    for (;;) {
        ax = (u16)rep_due();
        if (ax == 1) return 0x10000L | repk;
        if (ax && (u16)(BDA16(0x6C) - reptick) < 3) return 0;       /* 最多等 3 個時脈 / at most 3 ticks */
        if (qhead != qtail) return 0x10000L | q[qhead];
        if (pendv) return 0x10000L | pend;
        if (!(bios_key(fn & 0xFF00) >> 16)) return 0;
        ax = (u16)bios_key((fn & 0xFF00) - 0x0100);
        if (!process_key(ax)) { pend = ax; pendv = 1; return 0x10000L | ax; }
    }
}

/* API 'R?'：學習表從位移 off 起最多 128 位元組放進 ubuf / user dictionary chunk */
u16 c_usrread(u16 off)
{
    return dime_userdict_read(ctx, off, ubuf, sizeof ubuf);
}

extern u16 new16_off, new10_off;
/* 卸載：中斷向量還是我們的才能拆；釋放 XMS、清掉第 26 列。回傳 0 = 成功
   Unload, possible only while the vectors are still ours; frees XMS and clears row 26.  0 = done */
u16 c_unhook(void)
{
    u32 __far *ivt = (u32 __far *)MKFP(0, 0);
    u32 me16 = ((u32)pspseg << 16) | (u16)&new16_off;
    u32 me10 = ((u32)pspseg << 16) | (u16)&new10_off;
    u8 k;
    if (ivt[0x16] != me16) return 1;
    if (winmode && ivt[0x10] != me10) return 1;
    _disable();
    if (winmode) ivt[0x10] = old10;
    ivt[0x16] = old16;
    _enable();
    for (k = 0; k < nxhdl; k++) xms_call(0x0A00, xhdl[k]);
    if (cphdl) xms_call(0x0A00, cphdl);
    if (!winmode || textok()) {
        u16 __far *p = (u16 __far *)MKFP(tseg, BAR);
        for (k = 0; k < BARCELLS; k++) p[k] = 0x0720;
        if (winmode) {
            outw(0x3D4, ((u16)crtc09 << 8) | 0x09);
            outw(0x3D4, ((u16)crtc12 << 8) | 0x12);
        }
    }
    return 0;
}

/* INT 10h 之後重畫 / redraw after INT 10h */
void c_redraw(void) { draw_bar(); }

/* 填好給核心的回呼 / set the callbacks for the core */
void res_init(void)
{
    env.read = x_read;
    env.can_output = can_out;
}
