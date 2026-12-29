/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * DimeEdit.c - AlphaSmart NEO 的中文編輯 applet：注音輸入、編輯、自動存檔
 *              Chinese editor applet for the AlphaSmart NEO: Bopomofo input, editing, always saved
 *
 * 畫面：上面是文字，最底一列是輸入列。選字時輸入列換成候選字，組字移到上一列。
 * 送出文字後輸入列顯示聯想詞，按 ↓ 才開始選，其他按鍵照常。
 * 顯示用 DTRE 的 NEO 前端（dtre_neo.c），文件見 doc.h。
 * The screen is text with an input bar at the bottom.  While choosing, the bar shows candidates
 * and the composition moves to the row above.  After a commit the bar shows associated phrases;
 * Down starts choosing one and any other key acts as usual.  Drawing uses DTRE's NEO frontend (dtre_neo.c);
 * documents are in doc.h.
 * ========================================================================== */
#include "os3k.h"
#include "dime.h"
#include "dimeneo.h"
#include "doc.h"
#include "dtre_neo.h"

APPLET_HEADER_BEGIN
    APPLET_FLAGS(APPLET_FLAG_NEO_REQUIRED)
    APPLET_ID(DIME_NEO_ID_EDIT)
    APPLET_NAME("DIME Chinese Editor")
    APPLET_INFO("Copyright (c) 2026 Denir Li")
    APPLET_VERSION(0, 2, ' ')
    APPLET_LANGUAGE_EN_US
APPLET_HEADER_END

#define W        DTRE_NEO_SCR_W
#define MAX_CODE 16             /* DTRE 字型代號 1 到 16 / DTRE font codes run from 1 to 16 */
#define CTX_SIZE 18432          /* 要夠放 dime_ctx_size()；開啟時會檢查 / must hold dime_ctx_size(); checked when opening */

static struct {
    uint32_t ctxmem[CTX_SIZE / 4];
    dime_ctx *ctx;              /* NULL = 沒有詞庫，只能打英數 / no dictionary, Latin only */
    dime_env env;
    dime_neo_blob dict, assoc;  /* 字表 0 與 1 / tables 0 and 1 */
    dtre_font font;
    dtre_neo_line line;
    doc d;
    uint32_t cur[DOC_SLOTS], top[DOC_SLOTS];  /* 游標、畫面第一列的位置 / caret and first visible line */
    uint8_t slot;
    uint8_t code;               /* 字型代號，0 = 沒有 / font code, 0 = none */
    uint8_t chinese, layout;
    uint8_t full;               /* 上次插入失敗：空間不足 / the last insertion failed for lack of space */
    uint8_t noassoc, letters;   /* 關掉聯想詞；用 asdfghjkl; 選字 / associations off; choose with asdfghjkl; */
    uint8_t picking;            /* 正在選聯想詞 / choosing an associated phrase */
    uint8_t note;               /* 輸入列暫時顯示的訊息，NOTE_* / message shown in the bar for now */
    uint16_t cfirst;            /* 這一頁第一個候選字 / first candidate on the page */
} g;

enum { NOTE_NONE, NOTE_KEYS, NOTE_ASSOC };

#define CUR g.cur[g.slot]
#define TOP g.top[g.slot]

/* ============================ 詞庫與字型 / dictionary and font ============== */
static int table_read(void *user, dime_u16 table, dime_u32 off, dime_u16 len, void *dst)
{
    const dime_neo_blob *b = table ? &g.assoc : &g.dict;
    (void)user;
    if (off > b->len || len > b->len - off)
        return -1;
    memcpy(dst, b->data + off, len);
    return 0;
}

/* 向 applet 要字表的位址；沒裝時 data 是 NULL / ask an applet for its table; data is NULL if absent */
static dime_neo_blob find_table(uint16_t id)
{
    dime_neo_blob b = { 0, 0, 0 };
    uint32_t status = 0, index = AppletFindById(id);
    if (index)
        AppletSendMessage(index, (Message_e)DIME_NEO_MSG_DICT, (uint32_t)&b, &status);
    if (b.magic != DIME_NEO_MAGIC) {
        b.data = NULL;
        b.len = 0;
    }
    return b;
}

/* 每次進入 applet 時呼叫：詞庫的位址可能因為安裝其他 applet 而改變。同一份詞庫就保留學習結果。
 * Called on every entry: the dictionary may have moved when other applets were installed.  With
 * the same dictionary, what was learned is kept. */
static void open_dict(void)
{
    dime_neo_blob b = find_table(DIME_NEO_ID_DICT), a = find_table(DIME_NEO_ID_ASSOC);
    bool same = g.ctx && b.len == g.dict.len && a.len == g.assoc.len;
    g.dict = b;
    g.assoc = a;
    if (!b.data)
        g.ctx = NULL;
    if (!b.data || same)
        return;
    g.env.read = table_read;
    g.ctx = dime_ctx_size() <= CTX_SIZE ? dime_init(g.ctxmem, CTX_SIZE, &g.env) : NULL;
    if (g.ctx && dime_attach(g.ctx, 0) < 0)
        g.ctx = NULL;
    if (g.ctx) {
        if (a.data && dime_attach(g.ctx, 1) < 0)
            g.assoc.data = NULL;        /* 壞掉的聯想詞不影響打字 / bad associations do no harm */
        dime_set_bpmf_layout(g.ctx, g.layout);
    }
}

/* 從目前的代號往後找下一個有裝的字型 / the next installed font after the current code */
static bool next_font(void)
{
    int i, c = g.code;
    for (i = 0; i < MAX_CODE; i++) {
        c = c >= MAX_CODE ? 1 : c + 1;
        if (dtre_neo_open(&g.font, c) == DTRE_OK) {
            g.code = (uint8_t)c;
            return true;
        }
    }
    g.code = 0;
    return false;
}

/* ============================ 折行 / line breaking ========================= */
/* 常見範圍直接判斷，不查字型，長段落才不會慢
 * Common ranges are decided without the font, or long paragraphs would be slow. */
static int width(uint32_t c)
{
    if (c < 0x80)
        return g.font.narrow_w;
    if (c >= 0x2E80 && c < 0xFFE0)
        return g.font.wide_w;
    return dtre_advance(&g.font, c);
}

/* at 是一列的開頭，移到下一列的開頭；沒有下一列就回傳 false，*at 是文件結尾
 * *at starts a line: move it to the start of the next.  False, with *at at the end of the
 * document, when there is none. */
static bool line_next(uint32_t *at)
{
    uint32_t p = *at, q;
    int x = 0;
    while (p < g.d.len) {
        uint32_t c;
        q = p;
        c = doc_next(&g.d, &q);
        if (c == '\n') {
            *at = q;
            return true;
        }
        x += width(c);
        if (x > W) {
            *at = p;
            return true;
        }
        p = q;
    }
    *at = p;
    return false;
}

/* 包含 at 的那一列的開頭：從段落開頭往下折 / start of the line holding `at`, wrapping from the paragraph's start */
static uint32_t line_start(uint32_t at)
{
    uint32_t s = at, n;
    while (s && g.d.text[s - 1] != '\n')
        s--;
    for (;;) {
        n = s;
        if (!line_next(&n) || n > at)
            return s;
        s = n;
    }
}

/* 在 s 開頭的這一列，找最接近 x 的位置；行尾的換行之前為止
 * On the line starting at s, the position nearest x, no further than its line break. */
static uint32_t at_x(uint32_t s, int x)
{
    uint32_t end = s, p = s, q;
    int px = 0;
    bool more = line_next(&end);
    while (p < end) {
        uint32_t c;
        int w;
        q = p;
        c = doc_next(&g.d, &q);
        w = width(c);
        if (c == '\n' || px + w / 2 >= x || (more && q >= end && g.d.text[end - 1] != '\n'))
            break;
        px += w;
        p = q;
    }
    return p;
}

static int x_of(uint32_t s, uint32_t at)
{
    int x = 0;
    while (s < at)
        x += width(doc_next(&g.d, &s));
    return x;
}

/* ============================ 畫面 / drawing =============================== */
static int put(int x, uint32_t c)
{
    int n = dtre_neo_put(&g.line, &g.font, x, c < 0x20 ? ' ' : c);
    return n < 0 ? x : n;
}

/* kind 類的清單有幾項，沒開就是 0 / items in the open list of this kind, or 0 */
static int list_total(int kind)
{
    dime_cands c;
    if (!g.ctx || !g.chinese)
        return 0;
    dime_get_candidates(g.ctx, &c);
    return c.kind == kind ? c.total : 0;
}

/* 正在選的清單：候選字，或按過 ↓ 的聯想詞 / the list being chosen from: candidates, or associations after Down */
static int cands_open(void)
{
    int n = list_total(DIME_CL_SELECT);
    return !n && g.picking ? list_total(DIME_CL_ASSOC) : n;
}

/* 第 i 個候選字的選字鍵 / the key that picks candidate i */
static char sel_label(int i)
{
    return (g.letters ? "asdfghjkl;" : "1234567890")[i];
}

/* 捲動到看得見游標，再畫 rows 列文字 / scroll the caret into view and draw `rows` lines of text */
static void draw_text(int rows)
{
    uint32_t at, s;
    int r;
    if (CUR > g.d.len)
        CUR = g.d.len;
    TOP = line_start(TOP < CUR ? TOP : CUR);
    s = line_start(CUR);
    for (r = 0, at = TOP; r < rows && at != s; r++)
        if (!line_next(&at))
            break;
    if (at != s || r >= rows)           /* 在畫面下方：讓游標列成為最後一列 / below: make it the last row */
        for (TOP = s, r = 1; r < rows && TOP; r++)
            TOP = line_start(TOP - 1);
    at = TOP;
    for (r = 0; r < rows; r++) {
        uint32_t p = at, end = at;
        bool more = at <= g.d.len && line_next(&end);
        int x = 0;
        dtre_neo_clear(&g.line, &g.font);
        while (p < end) {
            uint32_t c = doc_next(&g.d, &p);
            if (c != '\n')
                x = put(x, c);
        }
        if (at == s) {
            x = x_of(s, CUR);
            if (x > W - 2)
                x = W - 2;
            dtre_neo_invert(&g.line, x, x + 2);
        }
        dtre_neo_show(&g.line, r * g.font.height);
        at = more ? end : g.d.len + 1;  /* 之後的列都空白 / the rest stay blank */
        if (at == s && !more)
            s = at + 1;
    }
}

static int put_text(int x, const uint16_t *s)
{
    while (*s)
        x = put(x, *s++);
    return x;
}

/* 剛切換的設定，下一個按鍵就消失 / a setting just changed; gone with the next key */
static void put_note(void)
{
    static const uint16_t keys[] = { 0x9078, 0x5B57, 0x9375, ' ', 0 },          /* 選字鍵 */
                          assoc[] = { 0x806F, 0x60F3, 0x5B57, ' ', 0 },         /* 聯想字 */
                          on[] = { 0x958B, 0 }, off[] = { 0x95DC, 0 },          /* 開 關 */
                          none[] = { 0x6C92, 0x6709, 0x5B89, 0x88DD, 0 };       /* 沒有安裝 */
    int x = put_text(2, g.note == NOTE_KEYS ? keys : assoc), i;
    if (g.note == NOTE_ASSOC)
        put_text(x, !g.assoc.data ? none : g.noassoc ? off : on);
    else
        for (i = 0; i < 10; i++)
            x = put(x, sel_label(i));
}

/* 輸入列：左邊是模式、組字或聯想詞，右邊是檔案編號
 * The bar: mode, composition or associated phrases at the left, and the file number at the right. */
static void draw_bar(int y)
{
    static const uint16_t names[5][2] = {
        { 0x5927, 0x5343 }, { 0x501A, 0x5929 }, { 0x8A31, 0x6C0F },     /* 大千 倚天 許氏 */
        { 0x82F1, 0x6578 }, { 0x6EFF, 0x4E86 } };                       /* 英數 滿了 */
    int m = g.full ? 4 : g.ctx && g.chinese ? g.layout : 3, x, i, n;
    dime_preedit pe;
    pe.len = 0;
    if (m < 3)
        dime_get_preedit(g.ctx, &pe);
    dtre_neo_clear(&g.line, &g.font);
    if (g.note) {
        put_note();
        dtre_neo_invert(&g.line, 0, W);
    } else if (pe.len) {
        /* 太長時從前面略過，保證看得到游標 / skip from the front if too long, keeping the caret visible */
        int start = 0, sum, caret;
        n = pe.len;
        do {
            for (sum = 0, i = start; i < pe.caret; i++)
                sum += width(pe.text[i]);
        } while (sum > W - 4 - g.font.wide_w && ++start);
        x = 2;
        caret = x;
        for (i = start; i < n && x + width(pe.text[i]) <= W; i++) {
            if (i == pe.caret)
                caret = x;
            x = put(x, pe.text[i]);
        }
        if (i == pe.caret)
            caret = x;
        dtre_neo_invert(&g.line, 0, W);
        dtre_neo_invert(&g.line, caret, caret + 2);
    } else if (m < 3 && (n = list_total(DIME_CL_ASSOC)) != 0) {
        x = put(2, 0x2193) + 4;                                         /* ↓ */
        for (i = 0; i < n; i++) {
            dime_u8 len, k;
            const dime_char32 *t = dime_candidate(g.ctx, (dime_u16)i, &len);
            int w = 0;
            for (k = 0; k < len; k++)
                w += width(t[k]);
            if (x + w > W)
                break;
            for (k = 0; k < len; k++)
                x = put(x, t[k]);
            x += 6;
        }
        dtre_neo_invert(&g.line, 0, W);
    } else {
        x = put(put(2, names[m][0]), names[m][1]);
        if (!g.ctx) {
            static const char hint[] = "  Install DimeDict";
            for (i = 0; hint[i]; i++)
                x = put(x, hint[i]);
        }
        put(W - 2 - g.font.narrow_w, '1' + g.slot);
        dtre_neo_invert(&g.line, 0, W);
    }
    dtre_neo_show(&g.line, y);
}

/* 從 first 起放得下幾個候選字；show 時也畫出來。每個是「選字鍵＋字」，間隔 4 點，右邊留給翻頁記號。
 * How many candidates fit from `first`; draws them too if `show`.  Each is its key and its text
 * with a gap of 4 dots; the right edge is kept for the paging mark. */
static int cand_page(int first, int total, bool show)
{
    int n = 0, x = 0, i, room = W - g.font.narrow_w;
    for (; n < 10 && first + n < total; n++) {
        dime_u8 len;
        const dime_char32 *t = dime_candidate(g.ctx, (dime_u16)(first + n), &len);
        int w = g.font.narrow_w;
        for (i = 0; i < len; i++)
            w += width(t[i]);
        if (n && x + w > room)
            break;
        if (show) {
            int x1 = put(x, sel_label(n));
            dtre_neo_invert(&g.line, x, x1);
            for (i = 0; i < len; i++)
                x1 = put(x1, t[i]);
        }
        x += w + 4;
    }
    return n;
}

/* 文字列和下面的列之間可能有幾點空隙，選字時畫過，要清掉。空隙一定比一列矮，畫一列空白即可。
 * 不用 RasterOp：System 3.2 沒有這個呼叫。
 * There may be a few dots between the text and the row below it, drawn on while choosing.  The gap
 * is always lower than a line, so a blank line covers it.  RasterOp would do, but System 3.2 lacks
 * that call. */
static void clear_gap(int y0, int y1)
{
    if (y1 > y0) {
        dtre_neo_clear(&g.line, &g.font);
        g.line.h = (uint8_t)(y1 - y0);
        dtre_neo_show(&g.line, y0);
    }
}

static void draw(void)
{
    int h = g.font.height, rows = (DTRE_NEO_SCR_H - h) / h, total;
    if (!g.code) {
        ClearScreen();
        SetCursorMode(CURSOR_MODE_HIDE);
        PutStringCentered(1, "No DTRE font installed");
        PutStringCentered(2, "Install DtreFont12.OS3KApp");
        return;
    }
    total = cands_open();
    if (!total) {
        draw_text(rows);
        clear_gap(rows * h, DTRE_NEO_SCR_H - h);
        draw_bar(DTRE_NEO_SCR_H - h);
        return;
    }
    if (g.picking) {                    /* 選聯想詞時沒有組字，文字列數不變 / nothing is composed, so the text keeps its rows */
        draw_text(rows);
        clear_gap(rows * h, DTRE_NEO_SCR_H - h);
    } else {
        draw_text(rows - 1);
        clear_gap((rows - 1) * h, DTRE_NEO_SCR_H - 2 * h);
        draw_bar(DTRE_NEO_SCR_H - 2 * h);
    }
    dtre_neo_clear(&g.line, &g.font);
    if (g.cfirst + cand_page(g.cfirst, total, true) < total || g.cfirst)
        dtre_neo_put(&g.line, &g.font, W - g.font.narrow_w, '>');
    dtre_neo_show(&g.line, DTRE_NEO_SCR_H - h);
}

/* 進入時和換字型後，畫面上有別的內容 / on entry and after a font change the screen holds something else */
static void redraw_all(void)
{
    ClearScreen();
    SetCursorMode(CURSOR_MODE_HIDE);
    draw();
}

/* ============================ 編輯 / editing =============================== */
static void insert(const uint8_t *s, uint32_t n)
{
    g.full = !doc_insert(&g.d, CUR, s, n);
    if (!g.full)
        CUR += n;
}

static void insert_char(uint32_t c)
{
    uint8_t b[4];
    insert(b, (uint32_t)utf8_put(b, c));
}

/* 取出輸入法送出的字 / take what the input method has committed */
static void take(void)
{
    dime_char32 c[16];
    dime_u16 n, i;
    while ((n = dime_take_commit(g.ctx, c, 16)) != 0) {
        uint8_t b[64];
        uint32_t len = 0;
        for (i = 0; i < n; i++)
            len += (uint32_t)utf8_put(b + len, c[i]);
        insert(b, len);
    }
}

static void commit(void)
{
    g.picking = 0;
    if (g.ctx) {
        dime_commit(g.ctx);
        take();
    }
}

static void open_slot(int slot)
{
    g.slot = (uint8_t)slot;
    g.full = !doc_open(&g.d, slot);
    /* 檔案可能被管理軟體換過，位置要落在字的開頭
     * Manager software may have replaced the file; put the positions on character boundaries. */
    if (CUR > g.d.len)
        CUR = g.d.len;
    while (CUR && CUR < g.d.len && (g.d.text[CUR] & 0xC0) == 0x80)
        CUR--;
    if (TOP > CUR)
        TOP = CUR;
}

static void edit_key(uint8_t k, bool ctrl)
{
    uint32_t s, p;
    switch (k) {
    case KEY_LEFT:
        CUR = doc_prev(&g.d, CUR);
        break;
    case KEY_RIGHT:
        if (CUR < g.d.len)
            doc_next(&g.d, &CUR);
        break;
    case KEY_UP:
        s = line_start(CUR);
        if (s)
            CUR = at_x(line_start(s - 1), x_of(s, CUR));
        break;
    case KEY_DOWN:
        s = p = line_start(CUR);
        if (line_next(&p))
            CUR = at_x(p, x_of(s, CUR));
        break;
    case KEY_HOME:
        CUR = ctrl ? 0 : line_start(CUR);
        break;
    case KEY_END:
        CUR = ctrl ? g.d.len : at_x(line_start(CUR), 0x7FFF);
        break;
    case KEY_BACKSPACE:
        if (CUR) {
            p = doc_prev(&g.d, CUR);
            if (doc_delete(&g.d, p, CUR - p))
                CUR = p;
            g.full = 0;
        }
        break;
    case KEY_DELETE:
        if (CUR < g.d.len) {
            p = CUR;
            doc_next(&g.d, &p);
            doc_delete(&g.d, CUR, p - CUR);
            g.full = 0;
        }
        break;
    case KEY_ENTER:
        insert_char('\n');
        break;
    }
}

/* ============================ 按鍵 / keys ================================== */
/* 功能鍵 -> 核心的 DIME_KEY_*；0 = 不是 / function key to DIME_KEY_*, or 0 */
static dime_u8 core_key(uint8_t k)
{
    switch (k) {
    case KEY_SPACE:     return DIME_KEY_SPACE;
    case KEY_ENTER:     return DIME_KEY_ENTER;
    case KEY_ESC:       return DIME_KEY_ESC;
    case KEY_BACKSPACE: return DIME_KEY_BACKSPACE;
    case KEY_LEFT:      return DIME_KEY_LEFT;
    case KEY_RIGHT:     return DIME_KEY_RIGHT;
    case KEY_UP:        return DIME_KEY_UP;
    case KEY_DOWN:      return DIME_KEY_DOWN;
    case KEY_HOME:      return DIME_KEY_HOME;
    case KEY_END:       return DIME_KEY_END;
    }
    return 0;
}

/* 選字。頁由這裡管，因為一頁放得下幾個要看字數，核心不知道
 * Choosing.  Pages are handled here: how many fit depends on their length, which the core cannot
 * know. */
static void pick(int i)
{
    dime_select(g.ctx, (dime_u16)(g.cfirst + i));
    g.picking = 0;
    take();                             /* 聯想詞選了就送出 / an association is committed at once */
}

static void cand_key(uint8_t k, char c, int total)
{
    int n = cand_page(g.cfirst, total, false), p, q, i;
    if (c > ' ') {
        if (c >= 'A' && c <= 'Z')       /* Caps Lock */
            c += 'a' - 'A';
        /* 數字鍵一直有效 / digits always work */
        for (i = 0; i < n; i++)
            if (c == sel_label(i) || c == "1234567890"[i]) {
                pick(i);
                return;
            }
        return;
    }
    switch (k) {
    case KEY_ENTER:
        pick(0);
        break;
    case KEY_ESC:
    case KEY_BACKSPACE:
        g.picking = 0;
        dime_feed(g.ctx, DIME_EV_KEY, DIME_KEY_ESC);
        break;
    case KEY_SPACE:
    case KEY_RIGHT:
    case KEY_DOWN:
        g.cfirst = (uint16_t)(g.cfirst + n < total ? g.cfirst + n : 0);
        break;
    case KEY_LEFT:
    case KEY_UP:
        for (p = q = 0; q < g.cfirst; q += cand_page(q, total, false))
            p = q;
        g.cfirst = (uint16_t)p;
        break;
    }
}

/* 中文模式的標點：Shift 的和 DOSIME 相同，再加上注音沒用到的 [ ] \ 與 { }
 * Punctuation in Chinese mode: the shifted keys as in DOSIME, plus [ ] \ and { }, which Bopomofo
 * does not use. */
static uint32_t punct(char c)
{
    static const char keys[] = "<>?:!\"()[]{}\\,.";
    static const uint16_t uni[] = { 0xFF0C, 0x3002, 0xFF1F, 0xFF1A, 0xFF01, 0x3001, 0xFF08, 0xFF09,
                                    0x300C, 0x300D, 0x300E, 0x300F, 0x3001, 0xFF0C, 0x3002 };
    int i;
    /* 大千的 , . 是注音，26 鍵排列的才是標點 / , and . are Bopomofo in the standard layout */
    for (i = 0; keys[i] && (i < 13 || g.layout != DIME_BPMF_DACHEN); i++)
        if (keys[i] == c)
            return uni[i];
    return 0;
}

/* 沒有 Ctrl 的按鍵。k = 鍵碼，c = 字元（0 = 功能鍵）
 * A key without Ctrl.  k is the key code and c the character, 0 for a function key. */
static void plain_key(uint8_t k, char c)
{
    dime_u8 ck = core_key(k);
    int total = cands_open();
    g.note = NOTE_NONE;
    if (total) {
        cand_key(k, c, total);
        draw();
        return;
    }
    if (k == KEY_DOWN && list_total(DIME_CL_ASSOC)) {
        g.picking = 1;
        g.cfirst = 0;
        draw();
        return;
    }
    if (g.ctx && g.chinese) {
        dime_u16 r;
        uint32_t u;
        g.cfirst = 0;
        if (ck)
            r = dime_feed(g.ctx, DIME_EV_KEY, ck);
        else if (!c)
            r = dime_feed(g.ctx, DIME_EV_OTHER, DIME_OTHER_NAV);
        else if ((u = punct(c)) != 0)
            r = dime_feed(g.ctx, DIME_EV_LITERAL, u);
        else if (c >= 'A' && c <= 'Z')          /* Shift 或 Caps Lock：直接打英文 / plain Latin letters */
            r = dime_feed(g.ctx, DIME_EV_OTHER, 0);
        else
            r = dime_feed(g.ctx, DIME_EV_BPMFKEY, (dime_u8)c);
        take();
        if (g.noassoc && list_total(DIME_CL_ASSOC))
            dime_feed(g.ctx, DIME_EV_KEY, DIME_KEY_ESC);
        if (r & DIME_R_CONSUMED) {
            draw();
            return;
        }
    }
    if (c >= ' ')
        insert_char((uint8_t)c);
    else
        edit_key(k, false);
    draw();
}

/* MSG_KEY：韌體只在按鍵沒有對應字元時才送，例如方向鍵和 Ctrl 組合
 * MSG_KEY: the firmware sends it only for keys with no character, such as arrows and Ctrl
 * combinations. */
static void key(uint32_t param)
{
    static const uint8_t files[DOC_SLOTS] = { KEY_FILE_1, KEY_FILE_2, KEY_FILE_3, KEY_FILE_4,
                                              KEY_FILE_5, KEY_FILE_6, KEY_FILE_7, KEY_FILE_8 };
    uint8_t k = (uint8_t)(param & 0x7F);
    int i;

    if ((param & (KEY_MOD_KEY_UP | KEY_MOD_ALT | KEY_MOD_CMD)) || !g.code)
        return;
    for (i = 0; i < DOC_SLOTS; i++)
        if (k == files[i]) {
            commit();
            g.note = NOTE_NONE;
            open_slot(i);
            draw();
            return;
        }
    if (!(param & KEY_MOD_CTRL)) {
        switch (k) {
        case KEY_ESC:  case KEY_BACKSPACE: case KEY_DELETE: case KEY_LEFT: case KEY_RIGHT:
        case KEY_UP:   case KEY_DOWN:      case KEY_HOME:   case KEY_END:
            plain_key(k, 0);
        }
        return;
    }
    g.note = NOTE_NONE;
    switch (k) {
    case KEY_SPACE:                             /* 中英切換 / Chinese or Latin */
        commit();
        g.chinese = !g.chinese;
        break;
    case KEY_L:                                 /* 注音鍵盤排列 / Bopomofo layout */
        commit();
        g.layout = g.layout >= DIME_BPMF_HSU ? 0 : g.layout + 1;
        if (g.ctx)
            dime_set_bpmf_layout(g.ctx, g.layout);
        break;
    case KEY_K:                                 /* 選字鍵：數字或字母 / choose with digits or letters */
        g.letters = !g.letters;
        g.note = NOTE_KEYS;
        break;
    case KEY_A:                                 /* 聯想詞開關 / associations on or off */
        commit();
        if (g.assoc.data)
            g.noassoc = !g.noassoc;
        g.note = NOTE_ASSOC;
        break;
    case KEY_F:                                 /* 字型 / font */
        next_font();
        redraw_all();
        return;
    case KEY_HOME:
    case KEY_END:
        commit();
        edit_key(k, true);
        break;
    default:
        return;
    }
    draw();
}

/* MSG_CHAR：可見字元、空白和 Enter / printable characters, space and Enter */
static void character(uint32_t param)
{
    if (!g.code)
        return;
    if (param == '\r')
        plain_key(KEY_ENTER, 0);
    else if (param == ' ')
        plain_key(KEY_SPACE, ' ');
    else if (param > ' ' && param < 0x7F)
        plain_key(KEY_NONE, (char)param);
}

void ProcessMessage(Message_e message, uint32_t param, uint32_t *status)
{
    *status = 0;
    switch (message) {
    case MSG_INIT:
        g.chinese = 1;
        break;
    case MSG_SETFOCUS:
        open_dict();
        if (!g.code)
            g.code = 12;
        if (dtre_neo_open(&g.font, g.code) != DTRE_OK)
            next_font();
        open_slot(g.slot);
        redraw_all();
        break;
    case MSG_KILLFOCUS:
        commit();
        g.note = NOTE_NONE;
        break;
    case MSG_REFRESH:
        redraw_all();
        break;
    case MSG_KEY:
        key(param);
        break;
    case MSG_CHAR:
        character(param);
        break;
    default:
        break;
    }
}
