/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * DimePad.c - DIME 的 PalmOS 前端：用 dime 打字的記事本
 *             PalmOS frontend: a notepad that types with dime
 *
 * Palm OS 沒有公開的全系統輸入法介面（中日文版的 TSM FEP 沒有公開文件，HackMaster
 * 式的系統呼叫修補在 OS 5 上不能用），所以第一版是獨立程式：用 Graffiti 或鍵盤組字，
 * 組字和候選字畫在底部（內容同 DOS 第 26 列），打好的字用選單 Copy All 複製到剪貼簿
 * （Big5 等雙位元組，或 UTF-8，見 Utf8Wanted），再貼到其他程式。中文都用 DIME GLYPH 的 16x16 點陣字自己畫，
 * 所以西文 Palm OS 也能顯示。
 * Palm OS has no public system-wide input method interface, so this first
 * version is a standalone notepad: compose with Graffiti or a keyboard, then
 * copy the text, DBCS or UTF-8 (see Utf8Wanted), to the clipboard.  CJK is drawn from our own glyphs.
 *
 * 資料庫（tools/dtb2pdb.py 產生，creator 'DIME'）：
 *   'Dtbl' 字表：DIME PHRASE、DIME ASSOC 先載入，其他依名稱排序
 *   'Dcpg' 編碼表：DIME CP950（偏好設定可改）  'Dgly' 點陣字：DIME GLYPH（--native）
 *   'Dusr' 學習表：DIME USER（程式結束時寫回）
 *   'Dcnv' 轉碼表：DIME S2T、T2S、T2J、J2T（選單 Convert），貼上雙位元組文字要 DIME BIG5 等
 *          （core/src/dime_conv.c；用到才開）
 *
 * 系統模式（Palm OS 3.5～4.x）：換掉系統呼叫 SysKeyboardDialog。在任何程式的文字欄位
 * 點鍵盤鈕時，常駐的小函式用 SysAppLaunch（帶新的全域變數）叫起 DimePad 的組字對話框，
 * 打完用 FldInsert 寫回原本的欄位；按 ABC 改用系統原本的鍵盤。這個做法參考了 PalmIME
 * （PIL 討論區，2002–2003）的概念，程式碼是依公開 SDK 另外寫的。
 * Palm OS 5 不支援系統呼叫修補，改用公開的通知 sysNotifyVirtualCharHandlingEvent：系統處理
 * 「開鍵盤」這個虛擬字元之前會先通知，其餘流程相同。
 * System mode (OS 3.5-4.x) replaces SysKeyboardDialog; a resident stub sub-launches
 * DimePad with its own globals and the result is inserted into the caller's field.
 * Palm OS 5 does not allow that, so there we register for the public notification sent
 * before the system handles the "open the keyboard" virtual character.
 *
 * 沒有可寫的全域變數：狀態放在 MemPtrNew 配置的 App 裡，指標存在 Feature 中。
 * No writable globals: state lives in an App block whose pointer is kept in a feature.
 * 需要 Palm OS 3.5（BmpCreate、BmpGetBits）。Requires Palm OS 3.5.
 * ========================================================================== */
#include <PalmOS.h>
#include "DimePadRsc.h"
#include "pmcore.h"
#include "bpmfkeys_glyph.h"                   /* 注音鍵面（OFL，見 NOTICE）/ key caps (OFL, see NOTICE) */
#include "bpmfkeys_hint.h"

#define kCreator   'DIME'
#define kMaxDb     (DIME_MAX_TABLES + 3)        /* + 編碼表、點陣字、轉碼表 / + encoder, glyphs, converter */
#define kPadMax    2048
#define kTop       16                           /* 標題列下方 / below the title */
#define kBarRows   3
#define kCmdKeyboard (sysAppLaunchCmdCustomBase + 1)   /* 系統模式的子程序啟動 / sub-launch */

/* Feature 編號 / feature numbers (creator kCreator) */
#define kFtrApp    0                            /* App*（執行中）*/
#define kFtrOldKbd 1                            /* 原本的 SysKeyboardDialog */
#define kFtrCodeH  2                            /* 鎖住的 code #1 / locked code resource */
#define kFtrDbId   3                            /* DimePad 的 LocalID */
#define kFtrCard   4
#define kFtrBusy   5                            /* 組字對話框開著（防止重入）/ dialog open, no re-entry */
#define kFtrNotify 7                            /* 1 = 用通知（OS 5），0 = 換系統呼叫 / notification or trap */
#define kFtrPrev   8                            /* 等著開對話框時，原本的表單 / the caller's form while waiting */
#define kFtrAbc    6       /* 下一次直接開系統鍵盤 / next time open the system keyboard */

#define kResDone   1
#define kResAbc    2
#define kResCancel 3

typedef struct KbdParam {                       /* 子程序啟動的參數 / sub-launch parameters */
    FieldType *fld;
    UInt16 kbd;
    UInt16 result;                              /* kRes* */
    MemHandle text;                             /* 結果文字，擁有者 0 / the result text, owner 0 */
    UInt16 len;
} KbdParam;

typedef struct Prefs {
    UInt16 codepage;                            /* 950、936、932、949 */
    UInt8 asdf, shiftSpace;
    UInt8 sysMode;                              /* 1 = 系統模式（重設後自動裝回）/ system mode, reinstalled after a reset */
    UInt8 mark;                                 /* 0 關、1 【祐】、2 [祐]（缺字「示右」）/ right-end mark off, full, ASCII brackets */
    UInt8 bpmflay;                                /* 注音鍵盤排列：0 大千、1 倚天 26、2 許氏 / Bopomofo layout */
    UInt8 nokb;                                 /* 1 = 不顯示螢幕鍵盤（預設顯示）/ 1 hides the soft keyboard */
} Prefs;

typedef struct App {
    dime_env env;
    void *mem;                                  /* dime 的記憶體 / dime's memory block */
    dime_ctx *ctx;
    ep_ime ime;
    DmOpenRef ref[kMaxDb];
    pm_db db[kMaxDb];
    UInt8 **rec[kMaxDb];                        /* 鎖住的記錄，用到才鎖 / records locked on first use */
    UInt16 ndb;
    UInt8 utf8;                                 /* 1 = 輸出 UTF-8 / UTF-8 output */
    UInt8 uglyph;                               /* 1 = 點陣字以 Unicode 排序 / glyphs in Unicode order */
    UInt32 cpn;                                 /* 編碼表的項數 / entries in the encoder table */
    Int16 cp, gly;                              /* 編碼表、點陣字的編號（-1 = 沒有）/ encoder and glyph databases, -1 = none */
    ep_glyinfo gi;                              /* 點陣字的格式 / glyph file layout */
    Coord cw, nw, ch;                           /* 寬字寬、窄字寬、列高 / cell metrics */
    BitmapType *bmp;                            /* 1-bit 畫字用 / glyph blitter */
    BitmapType *kbmp, *kbgrid;                  /* 螢幕鍵盤：注音鍵面、空白格線 / soft keyboard: Bopomofo faces, blank grid */
    UInt8 kbmode;                               /* KB_BPMF、KB_LOW、KB_UP */
    pm_pad pad;
    dime_u16 padbuf[kPadMax];
    Prefs prefs;
    Coord top, bottom, width;                   /* 畫面區域（視窗座標）/ drawing area */
    UInt16 done;                                /* 組字對話框的結果 / dialog result */
} App;

static void ToggleSysMode(App *a);

/* 程式狀態存在 feature 裡，因為有些啟動方式沒有全域變數 / the state hangs on a feature, since some launches have no globals */
static App *GetApp(void)
{
    UInt32 v = 0;
    FtrGet(kCreator, kFtrApp, &v);
    return (App *)v;
}

/* gcc 的結構複製會呼叫 memcpy / struct copies emitted by gcc */
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n)
{
    MemMove(d, s, (Int32)n);
    return d;
}

/* ---------------- 資料庫 / databases ---------------- */
/* 記錄第一次用到時鎖住，之後直接讀，關資料庫前才解開。每次都查詢、鎖定的話，二分搜尋一個字
 * 要做十幾次，開一次長的候選清單要兩三秒。
 * A record is locked the first time it is used and read directly after that, until the database
 * closes.  Querying and locking on every read made a long candidate list take 2-3 seconds. */
static int GetRec(void *user, dime_u16 db, dime_u16 rec, dime_u16 off, dime_u16 len, void *dst)
{
    App *a = (App *)user;
    const UInt8 *p;
    UInt8 *d = (UInt8 *)dst;
    if (db >= a->ndb || rec >= a->db[db].nrec) return -1;
    if (!(p = a->rec[db][rec])) {
        MemHandle h = DmQueryRecord(a->ref[db], rec);
        UInt32 want = a->db[db].shift >= 16 ? a->db[db].size
                    : rec + 1 < a->db[db].nrec ? (UInt32)1 << a->db[db].shift
                    : a->db[db].size - ((UInt32)rec << a->db[db].shift);
        if (!h || MemHandleSize(h) != want) return -1;      /* pm_read 已檢查總長 / pm_read checks the total */
        p = a->rec[db][rec] = (UInt8 *)MemHandleLock(h);
    }
    p += off;
    if (len > 16) MemMove(dst, p, len);
    else while (len--) *d++ = *p++;
    return 0;
}

/* 解開記錄並關資料庫 / unlock the records and close */
static void CloseDb(App *a, UInt16 db)
{
    UInt16 i;
    for (i = 0; i < a->db[db].nrec; i++)
        if (a->rec[db][i]) MemHandleUnlock(DmQueryRecord(a->ref[db], i));
    MemPtrFree(a->rec[db]);
    DmCloseDatabase(a->ref[db]);
}

/* 核心的 read 回呼：字表資料庫跨記錄讀取 / the core's read callback, reading across database records */
static int ReadTab(void *user, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    App *a = (App *)user;
    if (t >= a->ndb) return -1;
    return pm_read(&a->db[t], GetRec, a, t, off, len, dst);
}

/* 本地碼（Big5 等）；沒有就回傳 0。記事本和底部列一律用 Unicode，輸出 Big5 或點陣字以本地碼
 * 排序時才轉。 / The native code, 0 if none.  The pad and the bar hold Unicode; this is only needed
 * for DBCS output and for glyph files in native order. */
static UInt16 Native(App *a, dime_char32 c)
{
    dime_u16 u[2];
    int nu = 0;
    a->ime.cp_n = a->cpn;                       /* 平常是 0：ep_* 送出 UTF-16 / normally 0: UTF-16 */
    if (ep_can_output(&a->ime, c)) nu = ep_units(&a->ime, c, u);
    a->ime.cp_n = 0;
    return (UInt16)(nu == 2 ? (u[0] << 8 | u[1]) : nu ? u[0] : 0);
}

static Int32 FindGlyph(App *a, dime_char32 c);

/* 候選字只列看得到、也送得出去的 / only offer characters that can be both shown and sent */
static dime_bool CanOut(void *user, dime_char32 c)
{
    App *a = (App *)user;
    if (c < 0x80) return 1;
    if (!a->utf8) return Native(a, c) != 0;
    return a->uglyph ? FindGlyph(a, c) >= 0 : Native(a, c) != 0;
}

/* DTRE（顯示層）把編碼公布在 Feature ('DTRE', 3)：1 = UTF-8，0 = Big5。跟著它，輸入的字才顯示
 * 得出來；沒有 DTRE 時維持 Big5（GBKOS 等）。
 * DTRE, the display layer, publishes its encoding as feature ('DTRE', 3).  Follow it so that what
 * is typed can be read; without DTRE stay with the code page, as GBKOS and others expect. */
static Boolean Utf8Wanted(void)
{
    UInt32 v;
    return FtrGet('DTRE', 3, &v) == errNone && v == 1;
}

/* 開一個資料庫並記下記錄大小；回傳編號，失敗 -1 / open a database and note its record size; returns its number or -1 */
static Int16 OpenDb(App *a, UInt16 card, LocalID id)
{
    DmOpenRef r;
    UInt16 n;
    MemHandle h0, hl;
    if (a->ndb >= kMaxDb || !(r = DmOpenDatabase(card, id, dmModeReadOnly))) return -1;
    n = DmNumRecords(r);
    h0 = n ? DmQueryRecord(r, 0) : 0;
    hl = n ? DmQueryRecord(r, n - 1) : 0;
    if (!h0 || !hl || pm_db_setup(&a->db[a->ndb], n, (dime_u16)MemHandleSize(h0), (dime_u16)MemHandleSize(hl)) < 0) {
        DmCloseDatabase(r);
        return -1;
    }
    if (!(a->rec[a->ndb] = (UInt8 **)MemPtrNew((UInt32)n * sizeof(UInt8 *)))) { DmCloseDatabase(r); return -1; }
    MemSet(a->rec[a->ndb], (UInt32)n * sizeof(UInt8 *), 0);
    a->ref[a->ndb] = r;
    return (Int16)a->ndb++;
}

/* 依名稱開記憶體裡的資料庫 / open a database in RAM by name */
static Int16 OpenByName(App *a, const Char *name)
{
    LocalID id = DmFindDatabase(0, name);
    return id ? OpenDb(a, 0, id) : -1;
}

/* 'Dtbl' 字表：PHRASE、ASSOC 先，其他依名稱 / input tables, PHRASE and ASSOC first */
static void AttachTables(App *a)
{
    Char names[DIME_MAX_TABLES][dmDBNameLength];
    UInt16 n = 0, i, j, card;
    LocalID id;
    DmSearchStateType st;
    Boolean first = true;
    while (n < DIME_MAX_TABLES &&
           DmGetNextDatabaseByTypeCreator(first, &st, 'Dtbl', kCreator, false, &card, &id) == errNone) {
        first = false;
        DmDatabaseInfo(card, id, names[n], 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
        n++;
    }
    for (i = 1; i < n; i++)                     /* 插入排序 / insertion sort */
        for (j = i; j > 0; j--) {
            Int16 rj = StrCompare(names[j], "DIME PHRASE") == 0 ? 0 : StrCompare(names[j], "DIME ASSOC") == 0 ? 1 : 2;
            Int16 rk = StrCompare(names[j - 1], "DIME PHRASE") == 0 ? 0 : StrCompare(names[j - 1], "DIME ASSOC") == 0 ? 1 : 2;
            Char t[dmDBNameLength];
            if (rk < rj || (rk == rj && StrCompare(names[j - 1], names[j]) <= 0)) break;
            StrCopy(t, names[j]); StrCopy(names[j], names[j - 1]); StrCopy(names[j - 1], t);
        }
    for (i = 0; i < n; i++) {
        Int16 t = OpenByName(a, names[i]);
        if (t >= 0 && dime_attach(a->ctx, (dime_u16)t) < 0) { CloseDb(a, (UInt16)t); a->ndb--; }
    }
}

/* ---------------- 學習表 / user dictionary ---------------- */
static void LoadUser(App *a)
{
    LocalID id = DmFindDatabase(0, "DIME USER");
    DmOpenRef r;
    MemHandle h;
    if (!id || !(r = DmOpenDatabase(0, id, dmModeReadOnly))) return;
    if (DmNumRecords(r) && (h = DmQueryRecord(r, 0)) != 0) {
        UInt8 *p = (UInt8 *)MemHandleLock(h);
        UInt32 size = MemHandleSize(h), off = 0;
        while (off < size) {
            dime_u16 n = (dime_u16)(size - off > 512 ? 512 : size - off);
            dime_userdict_write(a->ctx, off, p + off, n);
            off += n;
        }
        MemHandleUnlock(h);
        dime_userdict_end(a->ctx);
    }
    DmCloseDatabase(r);
}

/* 學習表有變動時寫進資料庫 DIME USER / write the user dictionary to the database DIME USER if it changed */
static void SaveUser(App *a)
{
    LocalID id;
    DmOpenRef r;
    MemHandle h;
    UInt16 idx = 0;
    UInt32 size, off = 0;
    UInt8 buf[256];
    if (!a->ctx || !dime_userdict_dirty(a->ctx) || !(size = dime_userdict_bytes(a->ctx))) return;
    if (!(id = DmFindDatabase(0, "DIME USER"))) {
        if (DmCreateDatabase(0, "DIME USER", kCreator, 'Dusr', false) != errNone) return;
        id = DmFindDatabase(0, "DIME USER");
    }
    if (!id || !(r = DmOpenDatabase(0, id, dmModeReadWrite))) return;
    if (DmNumRecords(r)) h = DmResizeRecord(r, 0, size) ? DmGetRecord(r, 0) : 0;
    else h = DmNewRecord(r, &idx, size);
    if (h) {
        void *p = MemHandleLock(h);
        dime_u16 n;
        while ((n = dime_userdict_read(a->ctx, off, buf, sizeof buf)) != 0) { DmWrite(p, off, buf, n); off += n; }
        MemHandleUnlock(h);
        DmReleaseRecord(r, 0, true);
    }
    DmCloseDatabase(r);
}


/* ---------------- 螢幕鍵盤 / soft keyboard ----------------
 * 4 列 x 12 欄，每格 13x13，下面一列四個功能鍵（Space、Bksp、Enter、切換版面）。
 * 版面有三種：注音（鍵面是 10x10 點陣，右上角是 3x5 的實體鍵提示）、abc、ABC（後兩者直接輸入 ASCII）。
 * 注音版面點鍵時暫時把排列切成大千再送出對應的 ASCII 鍵，所以大千、倚天 26、許氏共用同一張鍵盤。
 * 4 rows x 12 columns of 13x13 keys plus a row of four function keys.  Layers: Bopomofo (faces drawn from
 * bitmaps), abc and ABC (plain ASCII, labels drawn with the system font).  A Bopomofo tap feeds the Dachen
 * ASCII key (the layout is switched to Dachen for that key), so all three layouts share this keyboard. */
#define KB_CELL 13
#define KB_COLS 12
#define KB_KEYROWS 4
#define KB_W   (KB_COLS * KB_CELL)              /* 156 */
#define KB_H   ((KB_KEYROWS + 1) * KB_CELL)     /* 65 */
#define KB_NFUNC 4
#define KB_BPMF 0
#define KB_LOW 1
#define KB_UP 2
#define KB_LAYERS 3

/* 每層每格送出的字元；注音層的標點是「Shift + 符號」（同實體鍵盤的 Shift+,.?:!"()）。
 * Chars per cell.  In the Bopomofo layer the last block is punctuation, sent as Shift + char. */
static const char *const kKbChars[KB_LAYERS][KB_KEYROWS] = {
    { "1234567890-<", "qwertyuiop>\"", "asdfghjkl;?!", "zxcvbnm,./:;" },
    { "1234567890-=", "qwertyuiop[]", "asdfghjkl;'\\", "zxcvbnm,./`" },
    { "!@#$%^&*()_+", "QWERTYUIOP{}", "ASDFGHJKL:\"|", "ZXCVBNM<>?~" }
};
static const char kKbModeName[KB_LAYERS][5] = { "BPMF", "abc", "ABC" };

/* 注音層：每格的鍵面編號（bpmfk_glyph 的索引）/ face index of each Bopomofo-layer cell */
/* 第 4 列最後一格「；」沒有對應的 Shift 鍵，直接送全形字元 / the last key (；) is fed as a literal */
static const UInt8 kKbFace[KB_KEYROWS][KB_COLS] = {
    {  0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 41 },
    { 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 42, 43 },
    { 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 44, 45 },
    { 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 46, 47 }
};

/* BmpCreate 的列寬：OS 5 起可以直接問；以前固定補到 16 點
 * row bytes of a 1-bpp BmpCreate bitmap: ask on OS 5, padded to 16 pixels before that */
static UInt16 RowBytes(BitmapType *bm, Coord w)
{
    UInt32 rom = 0;
    UInt16 rb = (UInt16)((w + 15) / 16 * 2);
    FtrGet(sysFtrCreator, sysFtrNumROMVersion, &rom);
    if (rom >= sysMakeROMVersion(5, 0, 0, sysROMStageDevelopment, 0)) BmpGetDimensions(bm, 0, 0, &rb);
    return rb;
}

/* 在螢幕鍵盤的點陣上點一點 / set one pixel of the soft keyboard bitmap */
static void KbPixel(UInt8 *bits, UInt16 rb, Coord x, Coord y)
{
    bits[y * rb + (x >> 3)] |= (UInt8)(0x80 >> (x & 7));
}

/* 功能鍵列第 i 個鍵的左緣 / left edge of key i in the function row */
static Coord KbFuncX(Coord i) { return (Coord)(i * KB_W / KB_NFUNC); }

/* 格線；faces 非 0 時畫注音鍵面和實體鍵提示 / the grid, plus the Bopomofo faces and 3x5 hints when faces != 0 */
static BitmapType *BuildKb(int faces)
{
    static const char hintrows[KB_KEYROWS][12] = { "1234567890-", "qwertyuiop", "asdfghjkl;", "zxcvbnm,./" };
    Err err;
    BitmapType *bm = BmpCreate(KB_W, KB_H, 1, NULL, &err);
    UInt8 *bits;
    UInt16 rb, r, c, k, y, x, i;
    if (!bm) return NULL;
    rb = RowBytes(bm, KB_W);
    bits = (UInt8 *)BmpGetBits(bm);
    MemSet(bits, (UInt32)rb * KB_H, 0);
    for (x = 0; x < KB_W; x++) { KbPixel(bits, rb, (Coord)x, 0); KbPixel(bits, rb, (Coord)x, (Coord)(KB_H - 1)); }
    for (y = 0; y < KB_H; y++) KbPixel(bits, rb, 0, (Coord)y);
    for (r = 0; r < KB_KEYROWS; r++) {
        for (c = 0; c < KB_COLS; c++) {
            UInt16 ox = (UInt16)(c * KB_CELL), oy = (UInt16)(r * KB_CELL);
            for (y = 0; y < KB_CELL; y++) KbPixel(bits, rb, (Coord)(ox + KB_CELL - 1), (Coord)(oy + y));
            if (faces) {
                UInt16 idx = kKbFace[r][c];
                for (y = 0; y < 10; y++)
                    for (x = 0; x < 10; x++)
                        if (bpmfk_glyph[idx][y] & (0x8000 >> x)) KbPixel(bits, rb, (Coord)(ox + 1 + x), (Coord)(oy + 3 + y));
                if (idx < BPMFK_NBPMF) {
                    Char ch = hintrows[r][c];
                    for (k = 0; BPMFK_HINT_CHARS[k] && BPMFK_HINT_CHARS[k] != ch; k++) ;
                    if (BPMFK_HINT_CHARS[k])
                        for (y = 0; y < 5; y++)
                            for (x = 0; x < 3; x++)
                                if (bpmfk_hint[k][y] & (4 >> x)) KbPixel(bits, rb, (Coord)(ox + 9 + x), (Coord)(oy + y));
                }
            }
        }
        for (x = 0; x < KB_W; x++) KbPixel(bits, rb, (Coord)x, (Coord)(r * KB_CELL + KB_CELL - 1));
    }
    for (i = 0; i < KB_NFUNC; i++)                          /* 功能列的格線 / function row grid */
        for (y = 0; y < KB_CELL; y++) KbPixel(bits, rb, (Coord)(KbFuncX((Coord)(i + 1)) - 1), (Coord)(KB_KEYROWS * KB_CELL + y));
    return bm;
}

/* ---------------- 畫字 / drawing ---------------- */
/* 找字形：檔案以 Unicode 或本地碼（lead<<8|trail）排序；回傳編號，沒有是 -1
 * Find a glyph; the file is in Unicode or native (lead<<8|trail) order.  -1 if absent */
static Int32 FindGlyph(App *a, dime_char32 c)
{
    UInt32 lo = 0, hi = a->gi.count;
    UInt16 code = a->uglyph ? (UInt16)c : Native(a, c);
    UInt8 k[2];
    if (a->gly < 0 || !code || c > 0xFFFF) return -1;
    while (lo < hi) {
        UInt32 mid = (lo + hi) >> 1;
        UInt16 v;
        if (ReadTab(a, (dime_u16)a->gly, a->gi.index + (mid << 1), 2, k) < 0) return -1;
        v = (UInt16)(k[0] | k[1] << 8);
        if (v == code) return (Int32)mid;
        if (v < code) lo = mid + 1; else hi = mid;
    }
    return -1;
}

/* 讀一個字的點陣 / read the bitmap of a character */
static Boolean Glyph(App *a, UInt16 c, UInt8 *bits)
{
    Int32 i = FindGlyph(a, c);
    if (i < 0) return a->gly >= 0 && ep_glyph_diy(&a->gi, c, bits);     /* 還沒造的字 / not drawn yet */
    return ReadTab(a, (dime_u16)a->gly, a->gi.glyphs + (UInt32)i * a->gi.size, a->gi.size, bits) == 0;
}

/* 比例字寬表（沒有就 NULL）/ the proportional ASCII width table, or NULL */
static const dime_u8 *PropW(App *a)
{
    return a->gly >= 0 && a->gi.ascii && a->gi.prop ? a->gi.pw : NULL;
}

/* 一格的寬度：ASCII 用字寬表或 a->nw，雙位元組 a->cw / cell width */
static Coord CellW(App *a, UInt16 code)
{
    return (Coord)ep_cellw(code, a->nw, a->cw, PropW(a));
}

/* 一格：寬度見 CellW；回傳寬度 / draw one cell, returns its width */
static Coord DrawCell(App *a, UInt16 code, Coord x, Coord y)
{
    UInt8 bits[128];
    if (code < 0x80 && (a->gly < 0 || !a->gi.ascii)) {          /* 16x16 字檔沒有 ASCII：系統字型 / no ASCII in 16x16 files: system font */
        Char c = (Char)code;
        if (code > 0x20) WinDrawChars(&c, 1, x + (a->nw - FntCharWidth(c)) / 2, y + (a->ch - FntCharHeight()) / 2);
        return a->nw;
    }
    if (code == 0x20) return CellW(a, code);
    if (Glyph(a, code, bits)) {
        UInt8 *dst = (UInt8 *)BmpGetBits(a->bmp);
        UInt16 rb, y2, k;
        rb = RowBytes(a->bmp, (Coord)(a->cw > a->nw ? a->cw : a->nw));
        for (y2 = 0; y2 < a->gi.h; y2++)                           /* 每列補到 Palm 的列寬 / pad rows */
            for (k = 0; k < rb; k++) dst[y2 * rb + k] = (UInt8)(k < a->gi.rowbytes ? bits[y2 * a->gi.rowbytes + k] : 0);
        WinDrawBitmap(a->bmp, x, y + (a->ch - a->gi.h) / 2);
    } else if (code >= 0x80) {
        RectangleType r;
        RctSetRectangle(&r, x + 1, y + 1, a->cw - 2, a->ch - 2);
        WinDrawRectangleFrame(simpleFrame, &r);                 /* 沒有字形：方框 / missing glyph */
    }
    return CellW(a, code);
}

static void NextLayout(App *a);

/* 右端標記占的寬度（含一格間隔）；沒開是 0 / width of the mark plus one narrow gap, 0 if off */
static Coord MarkPx(App *a)
{
    const dime_char32 *m;
    int n = dos_ime_mark(&a->ime.dos, &m), i, px = 0;
    for (i = 0; i < n; i++) px += CellW(a, m[i]);
    return (Coord)(n ? px + a->nw : 0);
}

/* 螢幕鍵盤下方預留的底部列高度（兩列），鍵盤位置因此不會隨組字列增減而跳動
 * rows kept free under the soft keyboard so it does not jump when the bar grows */
static Coord KbReserve(App *a) { return (Coord)((a->prefs.nokb || !a->kbmp) ? 0 : a->ch * 2); }

/* 取得底部列的內容並換列，回傳高度（點） / fetch and wrap the bar; returns its height in pixels */
static Coord BarHeight(App *a, dime_char32 *cells, dime_u8 *attr, UInt16 *n, int *rowstart, int *rows)
{
    *n = a->ime.dos.chinese ? ep_bar(&a->ime, cells, attr) : 0;
    while (*n && cells[*n - 1] == ' ') (*n)--;
    *rows = *n ? ep_layout(cells, *n, a->width - MarkPx(a), a->nw, a->cw, PropW(a), rowstart, KbReserve(a) ? 2 : kBarRows) : 0;
    return (Coord)(*rows * a->ch);
}

/* 重畫整個畫面：文字區、底部列、螢幕鍵盤 / redraw everything: text, bar and soft keyboard */
static void Draw(App *a)
{
    dime_char32 cells[DOS_BARCELLS];
    dime_u8 attr[DOS_BARCELLS];
    int rowstart[kBarRows], rows, r;
    UInt16 n, i, lines = 0, maxlines, skip;
    Coord bh = BarHeight(a, cells, attr, &n, rowstart, &rows), x = 0, y;
    Coord kbh = (a->prefs.nokb || !a->kbmp) ? 0 : KB_H;
    RectangleType all;
    RctSetRectangle(&all, 0, a->top, a->width, a->bottom - a->top);
    WinEraseRectangle(&all, 0);
    FntSetFont(stdFont);

    /* 記事本：從尾端往回算能放幾列 / show the tail of the pad that fits */
    maxlines = (UInt16)((a->bottom - a->top - (bh > KbReserve(a) ? bh : KbReserve(a)) - kbh) / a->ch);
    for (i = 0; i < a->pad.n; ) {               /* 先數總列數 / count lines */
        UInt16 u = a->pad.u[i], w = (UInt16)CellW(a, u);
        if (u == 0x0A) { lines++; x = 0; i++; continue; }
        if (x + w > a->width) { lines++; x = 0; }
        x += w; i++;
    }
    skip = lines + 1 > maxlines ? (UInt16)(lines + 1 - maxlines) : 0;
    x = 0; y = a->top; lines = 0;
    for (i = 0; i < a->pad.n; ) {
        UInt16 u = a->pad.u[i], w = (UInt16)CellW(a, u);
        if (u == 0x0A) { lines++; x = 0; i++; if (lines > skip) y += a->ch; continue; }
        if (x + w > a->width) { lines++; x = 0; if (lines > skip) y += a->ch; }
        if (lines >= skip) DrawCell(a, u, x, y);
        x += w; i++;
    }

    if (kbh) {                                  /* 螢幕鍵盤 / soft keyboard */
        Coord kx = (Coord)((a->width - KB_W) / 2), ky = (Coord)(a->bottom - KbReserve(a) - kbh), i, rr, cc;
        FntSetFont(stdFont);
        if (a->kbmode == KB_BPMF || !a->kbgrid) WinDrawBitmap(a->kbmp, kx, ky);
        else {
            WinDrawBitmap(a->kbgrid, kx, ky);
            for (rr = 0; rr < KB_KEYROWS; rr++)
                for (cc = 0; cc < KB_COLS; cc++) {
                    Char ch = kKbChars[a->kbmode][rr][cc];
                    WinDrawChars(&ch, 1, (Coord)(kx + cc * KB_CELL + (KB_CELL - FntCharWidth(ch)) / 2),
                                 (Coord)(ky + rr * KB_CELL + (KB_CELL - FntCharHeight()) / 2));
                }
        }
        for (i = 0; i < KB_NFUNC; i++) {
            const Char *t = i == 0 ? "Space" : i == 1 ? "Bksp" : i == 2 ? "Enter" : kKbModeName[a->kbmode];
            Coord w = (Coord)(KbFuncX((Coord)(i + 1)) - KbFuncX(i));
            WinDrawChars(t, StrLen(t), (Coord)(kx + KbFuncX(i) + (w - FntCharsWidth(t, StrLen(t))) / 2),
                         (Coord)(ky + KB_KEYROWS * KB_CELL + (KB_CELL - FntCharHeight()) / 2));
        }
    }

    /* 底部列 / the bar */
    for (r = 0; r < rows; r++) {
        int end = r + 1 < rows ? rowstart[r + 1] : n, k;
        RectangleType line;
        y = (Coord)(a->bottom - bh + a->ch * r);
        x = 0;
        RctSetRectangle(&line, 0, y, a->width, a->ch);
        WinDrawLine(0, y, a->width - 1, y);
        for (k = rowstart[r]; k < end; k++) {
            Coord w = DrawCell(a, (UInt16)cells[k], x, y);
            if (attr[k] == DOS_A_CUR) { RectangleType c; RctSetRectangle(&c, x, y, w, a->ch); WinInvertRectangle(&c, 0); }
            x += w;
        }
        if (r == 0 && a->ime.dos.markcells) {                  /* 第一列右端的標記 / mark at the right end of row 0 */
            const dime_char32 *m;
            int mn = dos_ime_mark(&a->ime.dos, &m), j;
            Coord mx = (Coord)(a->width - MarkPx(a) + a->nw);
            for (j = 0; j < mn; j++) {
                mx = (Coord)(mx + DrawCell(a, (UInt16)m[j], mx, y));
            }
        }
    }
}

/* ---------------- 按鍵 / keys ---------------- */
static void OnEvent(void *user, const ep_event *e)
{
    App *a = (App *)user;
    if (e->op == EP_CHANGED && e->confirmed) pm_pad_insert(&a->pad, e->text, e->len);
}

/* 回傳 true = 這個鍵是記事本的 / true = handled */
static Boolean Key(App *a, UInt16 chr, UInt16 keycode, UInt16 modifiers)
{
    unsigned mods, code = pm_key(chr, keycode, modifiers, &mods);
    if (!code) return false;                    /* 選單、啟動器等交給系統 / menu, launcher and so on belong to the system */
    if (!ep_key(&a->ime, code, mods)) {         /* 輸入法沒用掉：記事本的編輯鍵 / unused: an editing key of the pad */
        dime_u16 u = (dime_u16)chr;
        if (code == EP_K_BKSP) pm_pad_backspace(&a->pad);
        else if (code == EP_K_ENTER) { u = 0x0A; pm_pad_insert(&a->pad, &u, 1); }
        else if (chr >= 0x20 && chr < 0x7F && !(modifiers & (PM_OPTION | PM_CONTROL))) pm_pad_insert(&a->pad, &u, 1);
    }
    Draw(a);
    return true;
}

/* 底部列的候選字：回傳那一格的選字鍵（同按實體鍵），沒有就 0 / selection key of the candidate under the pen */
static int BarPick(App *a, Coord sx, Coord sy)
{
    dime_char32 cells[DOS_BARCELLS];
    dime_u8 attr[DOS_BARCELLS];
    int rowstart[kBarRows], rows, r, k, end, hit = -1;
    UInt16 n;
    Coord bh = BarHeight(a, cells, attr, &n, rowstart, &rows), x = 0;
    if (!rows || sy < a->bottom - bh || sy >= a->bottom) return 0;
    r = (sy - (a->bottom - bh)) / a->ch;
    if (r >= rows) return 0;
    end = r + 1 < rows ? rowstart[r + 1] : n;
    for (k = rowstart[r]; k < end; k++) {
        Coord w = CellW(a, (UInt16)cells[k]);
        if (sx < x + w) { hit = k; break; }
        x = (Coord)(x + w);
    }
    for (; hit >= 0; hit--)                     /* 往回找最近的標號（A_NUM）/ walk back to the label */
        if (attr[hit] == DOS_A_NUM && cells[hit] > 0x20 && cells[hit] < 0x7F) return (int)cells[hit];
    return 0;
}

/* 直接加一個 ASCII 字 / insert an ASCII character directly */
static void PadAscii(App *a, Char ch)
{
    dime_u16 u = (dime_u16)(UInt8)ch;
    ep_deactivate(&a->ime);                     /* 組字中的先送出 / flush any composition first */
    pm_pad_insert(&a->pad, &u, 1);
}

/* 螢幕鍵盤的一下點擊；回傳 true = 點在鍵盤或候選字上 / one tap; true if it hit the keyboard or a candidate */
static Boolean SoftTap(App *a, Coord sx, Coord sy)
{
    Coord kx, ky, col, row;
    int pk;
    if ((pk = BarPick(a, sx, sy)) != 0) {      /* 螢幕鍵盤關掉時也可以點 / also with the soft keyboard off */
        dime_cands cl;                       /* 聯想詞要 Shift+選字鍵，否則會當成注音 / associations need Shift */
        dime_get_candidates(a->ctx, &cl);
        ep_key(&a->ime, (unsigned)pk, cl.kind == DIME_CL_ASSOC ? EP_SHIFT : 0);
        Draw(a);
        return true;
    }
    if (a->prefs.nokb || !a->kbmp) return false;
    kx = (Coord)((a->width - KB_W) / 2);
    ky = (Coord)(a->bottom - KbReserve(a) - KB_H);
    if (sx < kx || sx >= kx + KB_W || sy < ky || sy >= ky + KB_H) return false;
    col = (Coord)((sx - kx) / KB_CELL);
    row = (Coord)((sy - ky) / KB_CELL);
    if (row < KB_KEYROWS) {
        Char ch = kKbChars[a->kbmode][row][col];
        if (a->kbmode != KB_BPMF) PadAscii(a, ch);
        else if (a->ime.dos.chinese) {
            if (row == 3 && col == 11) {        /* ； */
                ep_deactivate(&a->ime);
                dime_feed(a->ctx, DIME_EV_LITERAL, 0xFF1B);
            } else {
                dime_u8 old = dime_set_bpmf_layout(a->ctx, DIME_BPMF_DACHEN);
                ep_key(&a->ime, (unsigned)(UInt8)ch, StrChr("<>?:!\"", ch) ? EP_SHIFT : 0);
                dime_set_bpmf_layout(a->ctx, old);
            }
        }
    } else {
        Coord b = (Coord)(((sx - kx) * KB_NFUNC) / KB_W);
        dime_u16 u;
        switch (b) {
        case 0:                                 /* Space：一聲／選字；英文層直接送空白 / first tone or list; a blank in the Latin layer */
            if (a->kbmode != KB_BPMF) PadAscii(a, ' ');
            else if (!ep_key(&a->ime, ' ', 0)) { u = 0x20; pm_pad_insert(&a->pad, &u, 1); }
            break;
        case 1:
            if (!ep_key(&a->ime, EP_K_BKSP, 0)) pm_pad_backspace(&a->pad);
            break;
        case 2:
            if (!ep_key(&a->ime, EP_K_ENTER, 0)) { u = 0x0A; pm_pad_insert(&a->pad, &u, 1); }
            break;
        default:                                /* BPMF → abc → ABC → BPMF */
            ep_deactivate(&a->ime);
            a->kbmode = (UInt8)((a->kbmode + 1) % KB_LAYERS);
        }
    }
    Draw(a);
    return true;
}

/* 記事本轉成位元組（UTF-8 或 Big5 等）；h 是結果，回傳長度 / the pad as bytes, UTF-8 or DBCS */
static UInt16 PadBytes(App *a, MemHandle *h)
{
    UInt16 i, n = 0, max = (UInt16)(a->pad.n * 3);
    Char *p;
    if (!(*h = MemHandleNew(max + 1))) return 0;
    p = (Char *)MemHandleLock(*h);
    if (a->utf8) n = pm_pad_bytes(&a->pad, p, max);
    else for (i = 0; i < a->pad.n; i++) {
        UInt16 c = a->pad.u[i];
        if (c >= 0x80 && !(c = Native(a, c))) c = '?';
        if (c > 0xFF) p[n++] = (Char)(c >> 8);
        p[n++] = (Char)c;
    }
    MemHandleUnlock(*h);
    return n;
}

/* 全部文字放上剪貼簿 / copy the whole text to the clipboard */
static void Copy(App *a)
{
    MemHandle h;
    UInt16 n = PadBytes(a, &h);
    if (!h) return;
    ClipboardAddItem(clipboardText, MemHandleLock(h), n);
    MemHandleUnlock(h);
    MemHandleFree(h);
}

/* ---------------- 漢字轉碼與貼上 / text conversion and paste ---------------- */
typedef struct ConvRun {                        /* 約 7 KB，用時才配置 / about 7 KB, allocated when used */
    dime_conv cv;
    dime_cv_table tab;
    App *a;
    UInt16 db;
    UInt16 n, over;                             /* 輸出的單位數、放不下的 / units written, units that did not fit */
    UInt8 half, have;
    dime_u16 out[kPadMax];
} ConvRun;

/* 轉碼表的 read 回呼 / read callback for conversion tables */
static int ConvRead(void *user, dime_u32 off, void *dst, dime_u16 n)
{
    ConvRun *r = (ConvRun *)user;
    return ReadTab(r->a, r->db, off, n, dst) == 0;
}

static void ConvOut(void *user, const dime_u8 *p, dime_u16 n)     /* UTF-16BE -> 單位 / units */
{
    ConvRun *r = (ConvRun *)user;
    while (n--) {
        UInt8 b = *p++;
        if (!r->have) { r->half = b; r->have = 1; continue; }
        r->have = 0;
        if (r->n < kPadMax) r->out[r->n++] = (dime_u16)((UInt16)r->half << 8 | b);
        else r->over++;
    }
}

/* 把 len 位元組轉成 UTF-16 放進 ConvRun。name 是轉碼表（字形轉換或字碼表），0 = 不需要表。
 * Convert len bytes to UTF-16.  name is the table (a script or a charset), or 0 for none. */
static ConvRun *Convert(App *a, const Char *name, UInt8 from, const UInt8 *p, UInt32 len)
{
    ConvRun *r = (ConvRun *)MemPtrNew(sizeof(ConvRun));
    Int16 t = -1;
    Boolean ok = false;
    if (!r) return 0;
    MemSet(r, sizeof(ConvRun), 0);
    r->a = a;
    if (name) {
        t = OpenByName(a, name);
        if (t >= 0) {
            r->db = (UInt16)t;
            ok = dime_cv_open(&r->tab, ConvRead, r, a->db[t].size) == 0;
        }
    }
    if (!name || ok) {
        ok = dime_conv_init(&r->cv, from, from == DIME_CV_TABLE ? &r->tab : 0, DIME_CV_UTF16BE, 0, ConvOut, r) == 0;
        if (ok && name && from != DIME_CV_TABLE) ok = dime_conv_script(&r->cv, &r->tab) == 0;
        if (ok) {
            while (len) {
                UInt16 n = (UInt16)(len > 512 ? 512 : len);
                dime_conv_write(&r->cv, p, n);
                p += n; len -= n;
            }
            dime_conv_end(&r->cv);
        }
    }
    if (t >= 0) { CloseDb(a, (UInt16)t); a->ndb--; }
    if (!ok) { FrmCustomAlert(NoConvAlert, name ? name : "", "", ""); MemPtrFree(r); return 0; }
    return r;
}

/* 告訴使用者有幾個字轉不過去或放不下 / report how many characters were lost or did not fit */
static void Lost(UInt16 n)
{
    Char num[maxStrIToALen];
    if (!n) return;
    StrIToA(num, n);
    FrmCustomAlert(ConvLostAlert, num, "", "");
}

/* 雙位元組版顯示不了、也複製不出去的字數 / characters a DBCS setup can neither show nor copy */
static UInt16 Unshown(App *a, const dime_u16 *u, UInt16 n)
{
    UInt16 i, k = 0;
    if (a->utf8) return 0;
    for (i = 0; i < n; i++)
        if (u[i] >= 0x80 && !Native(a, u[i])) k++;
    return k;
}

/* 轉換記事本裡的全部文字 / convert all text of the pad */
static void ConvertPad(App *a, UInt16 which)
{
    static const char names[4][9] = { "DIME S2T", "DIME T2S", "DIME T2J", "DIME J2T" };
    ConvRun *r;
    if (!a->pad.n) return;
    /* 68k 是大端序：記事本的單位直接就是 UTF-16BE / big-endian: the units already are UTF-16BE */
    r = Convert(a, names[which], DIME_CV_UTF16BE, (const UInt8 *)a->pad.u, (UInt32)a->pad.n * 2);
    if (!r) return;
    MemMove(a->pad.u, r->out, (Int32)r->n * 2);
    a->pad.n = r->n;
    Lost((UInt16)(r->over + Unshown(a, r->out, r->n)));
    MemPtrFree(r);
}

/* 剪貼簿 -> 記事本尾端：UTF-8 版直接解，雙位元組版用 DIME BIG5 等（純 ASCII 不用表）
 * clipboard to the end of the pad; DBCS text needs its charset table, plain ASCII does not */
static void Paste(App *a)
{
    UInt16 len = 0, i, room;
    MemHandle h = ClipboardGetItem(clipboardText, &len);
    const UInt8 *p;
    const Char *name = 0;
    UInt8 from = DIME_CV_UTF8;
    ConvRun *r;
    if (!h || !len) return;
    p = (const UInt8 *)MemHandleLock(h);
    if (!a->utf8) {
        for (i = 0; i < len && p[i] < 0x80; i++) ;
        if (i < len) {
            from = DIME_CV_TABLE;
            name = a->prefs.codepage == 936 ? "DIME GBK" : a->prefs.codepage == 932 ? "DIME SJIS"
                 : a->prefs.codepage == 949 ? "DIME CP949" : "DIME BIG5";
        }
    }
    r = Convert(a, name, from, p, len);
    MemHandleUnlock(h);
    if (!r) return;
    room = (UInt16)(a->pad.max - a->pad.n);
    pm_pad_insert(&a->pad, r->out, r->n);
    Lost((UInt16)(r->over + (r->n > room ? r->n - room : 0) + r->cv.bad));
    MemPtrFree(r);
}

/* 主表單的事件 / events of the main form */
static Boolean MainHandler(EventType *e)
{
    App *a = GetApp();
    switch (e->eType) {
    case frmOpenEvent:
        FrmDrawForm(FrmGetActiveForm());
        Draw(a);
        return true;
    case frmUpdateEvent:
        FrmDrawForm(FrmGetActiveForm());
        Draw(a);
        return true;
    case keyDownEvent:
        return Key(a, e->data.keyDown.chr, e->data.keyDown.keyCode, e->data.keyDown.modifiers);
    case penDownEvent:                          /* 點底部列左邊：中英切換 / tap the bar label */
        if (SoftTap(a, e->screenX, e->screenY)) return true;
        if (e->screenY >= a->bottom - a->ch * kBarRows && e->screenY < a->bottom && e->screenX < 48 && a->ime.dos.chinese) {
            ep_key(&a->ime, ' ', EP_CTRL);
            Draw(a);
            return true;
        }
        return false;
    case menuEvent:
        switch (e->data.menu.itemID) {
        case MenuCopy:   ep_deactivate(&a->ime); Copy(a); break;
        case MenuPaste:  ep_deactivate(&a->ime); Paste(a); break;
        case MenuClear:  dime_reset(a->ctx); a->pad.n = 0; break;
        case MenuToggle: ep_key(&a->ime, ' ', EP_CTRL); break;
        case MenuNext:   ep_key(&a->ime, ' ', EP_CTRL | EP_SHIFT); break;
        case MenuSysMode: ToggleSysMode(a); break;
        case MenuSoftKb: a->prefs.nokb = (UInt8)!a->prefs.nokb; break;
        case MenuBpmfLayout: NextLayout(a); break;
        case MenuMark:
            a->prefs.mark = (UInt8)((a->prefs.mark + 1) % 3);        /* 關 → 【祐】→ [祐] / off, full width, half width */
            dos_ime_set_mark(&a->ime.dos, a->prefs.mark, CanOut, a);
            break;
        default:
            if (e->data.menu.itemID >= MenuS2T && e->data.menu.itemID <= MenuJ2T) {
                ep_deactivate(&a->ime);
                ConvertPad(a, (UInt16)(e->data.menu.itemID - MenuS2T));
            }
            if (e->data.menu.itemID >= MenuAdd2 && e->data.menu.itemID <= MenuAdd5)
                ep_key(&a->ime, (unsigned)('2' + e->data.menu.itemID - MenuAdd2), EP_FUNC);   /* 同 Alt+n */
        }
        Draw(a);
        return true;
    default:
        return false;
    }
}

/* ---------------- 啟動與結束 / start and stop ---------------- */
static Err AppStart(void)
{
    App *a;
    UInt32 rom = 0;
    UInt16 size = sizeof(Prefs);
    Err err;
    FtrGet(sysFtrCreator, sysFtrNumROMVersion, &rom);
    if (rom < sysMakeROMVersion(3, 5, 0, sysROMStageRelease, 0)) { FrmAlert(RomAlert); return 1; }
    if (!(a = (App *)MemPtrNew(sizeof(App)))) return memErrNotEnoughSpace;
    MemSet(a, sizeof(App), 0);
    FtrSet(kCreator, kFtrApp, (UInt32)a);
    a->prefs.codepage = 950;
    PrefGetAppPreferences(kCreator, 0, &a->prefs, &size, true);
    a->env.user = a;
    a->env.read = ReadTab;
    a->env.can_output = CanOut;
    if (!(a->mem = MemPtrNew(dime_ctx_size())) || !(a->ctx = dime_init(a->mem, dime_ctx_size(), &a->env)))
        return memErrNotEnoughSpace;
    a->cp = a->gly = -1;
    AttachTables(a);
    if (!dime_engine_count(a->ctx)) { FrmAlert(NoTableAlert); return 1; }
    {
        Char name[16];
        StrPrintF(name, "DIME CP%u", a->prefs.codepage);
        a->cp = OpenByName(a, name);
        a->gly = OpenByName(a, "DIME GLYPH");
    }
    ep_init(&a->ime, a->ctx, 0, OnEvent, a);
    if (a->cp < 0 || ep_set_encoder(&a->ime, ReadTab, a, (dime_u16)a->cp) < 0) { FrmAlert(NoTableAlert); return 1; }
    a->cpn = a->ime.cp_n;
    a->utf8 = Utf8Wanted();
    a->ime.cp_n = 0;                            /* 送出 UTF-16，見 Native、PadBytes / UTF-16 to the pad */
    if (a->gly >= 0) {                          /* DIMEGLY1（16x16）或 DIMEGLY2（精品點陣體等）/ either glyph file format */
        UInt8 h[EP_GLYHDR];                     /* 有字寬表時檔頭 128 位元組 / 128 bytes with a width table */
        if (ReadTab(a, (dime_u16)a->gly, 0, 32, h) < 0) a->gly = -1;
        else if ((h[15] & 2) && ReadTab(a, (dime_u16)a->gly, 0, EP_GLYHDR, h) < 0) a->gly = -1;
        if (a->gly >= 0 && (ep_glyph_info(h, (h[15] & 2) ? EP_GLYHDR : 32, &a->gi) < 0 || a->gi.size > 128)) a->gly = -1;
        if (a->gly >= 0) {                      /* DBCS 碼都在 8140h 以上 / DBCS codes start at 8140h */
            UInt8 k[2];
            a->uglyph = (UInt8)(h[7] == '2' ? !(h[15] & 1)
                                : ReadTab(a, (dime_u16)a->gly, a->gi.index, 2, k) == 0 && k[1] < 0x81);
        }
    }
    a->cw = a->gly >= 0 ? a->gi.w : 16;
    a->nw = a->gly >= 0 && a->gi.ascii ? a->gi.nw : 8;
    a->ch = a->gly >= 0 && a->gi.ascii ? a->gi.h : (a->gly >= 0 && a->gi.h > 16 ? a->gi.h : 16);
    a->ime.dos.big5ui = (dime_u8)(DmFindDatabase(0, "DIME PHRASE") != 0);
    if (a->prefs.asdf) dos_ime_set_asdf(&a->ime.dos);
    if (a->prefs.shiftSpace) a->ime.dos.togmask = 0x03;
    dos_ime_set_layout(&a->ime.dos, a->prefs.bpmflay);
    dos_ime_set_mark(&a->ime.dos, a->prefs.mark, CanOut, a);
    LoadUser(a);
    a->bmp = BmpCreate((Coord)(a->cw > a->nw ? a->cw : a->nw), (Coord)(a->gly >= 0 ? a->gi.h : 16), 1, NULL, &err);
    a->kbmp = BuildKb(1);
    a->kbgrid = BuildKb(0);
    a->pad.u = a->padbuf;
    a->pad.max = kPadMax;
    a->pad.narrow = 0;
    a->top = kTop; a->bottom = 160; a->width = 160;
    {                                           /* Dana（560x160）、Handera 原生模式等較大的螢幕 / larger displays */
        Coord dw = 160, dh = 160;
        WinGetDisplayExtent(&dw, &dh);
        if (dw >= 160 && dh >= 160) { a->width = dw; a->bottom = dh; }
    }
    return a->bmp ? errNone : err;
}

/* 存學習表和偏好，釋放全部資源 / save the user dictionary and preferences and release everything */
static void Cleanup(App *a)
{
    UInt16 i;
    if (!a) return;
    SaveUser(a);
    PrefSetAppPreferences(kCreator, 0, 1, &a->prefs, sizeof(Prefs), true);
    for (i = 0; i < a->ndb; i++) CloseDb(a, i);
    if (a->bmp) BmpDelete(a->bmp);
    if (a->kbmp) BmpDelete(a->kbmp);
    if (a->kbgrid) BmpDelete(a->kbgrid);
    if (a->mem) MemPtrFree(a->mem);
    MemPtrFree(a);
    FtrUnregister(kCreator, kFtrApp);
}

/* 程式結束 / application shutdown */
static void AppStop(void)
{
    FrmCloseAllForms();
    Cleanup(GetApp());
}


/* ---------------- 系統模式 / system mode ---------------- */
/* OS 5 用通知；測試時（tests/palm/hvch.c）舊版也可以強迫用通知
 * notifications on OS 5; a test build can force them on older versions, see tests/palm/hvch.c */
static Boolean UseNotify(void)
{
#ifdef DIME_TEST_NOTIFY
    return true;
#else
    UInt32 rom = 0;
    FtrGet(sysFtrCreator, sysFtrNumROMVersion, &rom);
    return rom >= sysMakeROMVersion(5, 0, 0, sysROMStageDevelopment, 0);
#endif
}

/* 目前作用中的可編輯欄位 / the focused editable field of the active form */
static FieldType *ActiveField(void)
{
    FormType *f = FrmGetActiveForm();
    UInt16 i;
    FieldAttrType attr;
    FieldType *fld;
    if (!f || (i = FrmGetFocus(f)) == noFocus) return 0;
    if (FrmGetObjectType(f, i) == frmFieldObj) fld = (FieldType *)FrmGetObjectPtr(f, i);
    else if (FrmGetObjectType(f, i) == frmTableObj)     /* 通訊錄、行事曆、待辦的欄位在表格裡 / fields inside a table: */
        fld = TblGetCurrentField((TableType *)FrmGetObjectPtr(f, i));   /* Address, Date Book, To Do */
    else return 0;
    if (!fld) return 0;
    FldGetAttributes(fld, &attr);
    return attr.editable ? fld : 0;
}

/* 常駐的替代函式：在呼叫者的程式裡執行，不碰全域變數、不用字串常數；
   實際工作交給帶新全域變數的子程序啟動。
   The resident replacement runs inside the calling application: no globals and
   no string literals here; the work happens in a sub-launch with its own globals. */
static Boolean KbdRun(KeyboardType kbd)          /* false = 交給系統的鍵盤 / leave it to the system */
{
    UInt32 v = 0, id = 0, card = 0, busy = 0, res;
    KbdParam p;
    FtrGet(kCreator, kFtrBusy, &busy);
    if (FtrGet(kCreator, kFtrAbc, &v) == errNone) { FtrUnregister(kCreator, kFtrAbc); busy = 1; }
    p.fld = busy ? 0 : ActiveField();
    p.kbd = (UInt16)kbd;
    p.result = kResAbc;
    p.text = 0; p.len = 0;
    if (p.fld && FtrGet(kCreator, kFtrDbId, &id) == errNone && FtrGet(kCreator, kFtrCard, &card) == errNone) {
        /* 子程序結束時，它配置的記憶體全部收回，所以會替欄位或游標配置記憶體的事都在這裡
           （原程式）做：空欄位的 FldInsert 會配置文字區塊，亮著的游標會存底下的畫面。
           Memory allocated during the sub-launch is reclaimed when it ends.  So whatever makes
           the system allocate for the field or the caret happens here, in the calling program:
           FldInsert allocates the text of an empty field, and a lit caret saves what is under it. */
        Boolean caret = InsPtEnabled();
        InsPtEnable(false);
        /* 用自己的堆疊（大小見 dime.def）：原程式的堆疊只有 4 KB 左右，不夠放對話框
           a stack of its own (size in dime.def): the caller's, about 4 KB, is too small for the dialog */
        SysAppLaunch((UInt16)card, (LocalID)id, sysAppLaunchFlagNewGlobals | sysAppLaunchFlagNewStack, kCmdKeyboard, &p, &res);
        InsPtEnable(caret);
        if (p.text) {
            FldInsert(p.fld, (Char *)MemHandleLock(p.text), p.len);     /* 取代選取的文字並重畫 / replaces the selection */
            MemHandleUnlock(p.text);
            MemHandleFree(p.text);
        }
        if (p.result == kResAbc) {
            /* 對話框剛關，原表單要到下一輪事件才又成為作用中視窗，這時系統鍵盤只會嗶一聲。
               The caller's form becomes the active window again only at the next event; until
               then the system keyboard just beeps.  So ask for it with a key event. */
            FtrSet(kCreator, kFtrAbc, 1);
            EvtEnqueueKey(kbd == kbdNumbersAndPunc ? keyboardNumericChr : keyboardAlphaChr, 0, commandKeyMask);
        }
        return true;
    }
    return false;
}

/* 取代系統鍵盤對話框的進入點；我們不處理時呼叫原本的 / entry that replaces the system keyboard dialog; falls back to the original */
static void KbdStub(KeyboardType kbd)
{
    UInt32 v = 0;
    if (KbdRun(kbd)) return;
    if (FtrGet(kCreator, kFtrOldKbd, &v) == errNone && v) ((void (*)(KeyboardType))v)(kbd);
}

/* OS 5：系統處理虛擬字元之前的通知。通知廣播到一半時不能開對話框（3.5 版那時收不到觸控筆
   事件，文件也不建議），所以只做一個不顯示的表單、排一個事件就返回；原程式的事件迴圈把事件
   交給 KbdLater，這時廣播已經結束，再開對話框。用回呼函式而不是啟動碼，這樣 FldInsert 替欄位
   配置的記憶體才屬於原程式。不碰全域變數和字串常數，同 KbdStub。
   The OS 5 notification sent before a virtual character is handled.  A dialog must not run inside
   the broadcast (pen events do not arrive then on 3.5, and the documentation advises against it),
   so this only makes an invisible form and queues an event.  The caller's event loop passes that to
   KbdLater, after the broadcast.  Callbacks rather than launch codes, so that memory allocated by
   FldInsert belongs to the calling program. */
#define kEvtLater ((eventsEnum)(firstUserEvent + 0x1D1E))

/* 收到排程的事件後才開組字對話框 / open the dialog once the queued event arrives */
static Boolean KbdLater(EventType *e)
{
    UInt32 v = 0;
    KeyboardType kbd;
    if (e->eType != kEvtLater) return false;
    kbd = (KeyboardType)e->data.generic.datum[0];
    FrmDeleteForm(FrmGetActiveForm());
    FtrGet(kCreator, kFtrPrev, &v);
    FtrUnregister(kCreator, kFtrPrev);
    if (!v) return true;
    FrmSetActiveForm((FormType *)v);
    KbdRun(kbd);
    return true;
}

/* 排一個事件，等目前的處理結束再開對話框 / queue an event so that the dialog opens after the current handling */
static Boolean KbdQueue(KeyboardType kbd)
{
    UInt32 v = 0;
    EventType e;
    FormType *prev, *f;
    if (FtrGet(kCreator, kFtrAbc, &v) == errNone) { FtrUnregister(kCreator, kFtrAbc); return false; }   /* 按了 ABC / the ABC button was tapped */
    if (FtrGet(kCreator, kFtrBusy, &v) == errNone && v) return false;
    if (!ActiveField()) return false;
    prev = FrmGetActiveForm();
    if (!(f = FrmNewForm(KbdForm, 0, 0, 0, 1, 1, false, 0, 0, 0))) return false;
    FtrSet(kCreator, kFtrPrev, (UInt32)prev);
    FrmSetEventHandler(f, KbdLater);
    FrmSetActiveForm(f);
    MemSet(&e, sizeof e, 0);
    e.eType = kEvtLater;
    e.data.generic.datum[0] = (UInt16)kbd;
    EvtAddEventToQueue(&e);
    return true;
}

/* 虛擬字元的通知：攔下鍵盤字元 / notification of virtual characters: catch the keyboard ones */
static Err KbdNotify(SysNotifyParamType *n)
{
    const SysNotifyVirtualCharHandlingType *d = (const SysNotifyVirtualCharHandlingType *)n->notifyDetailsP;
    UInt16 c, m;
    if (n->handled || !d) return errNone;
    c = d->keyDown.chr;
    m = d->keyDown.modifiers;
    /* 文件只說 hede 是處理器的位元組順序，hvch 沒說；兩種都認得
       the reference warns about native byte order only for another notification; accept either here */
    if (!(m & commandKeyMask) && (m >> 8 & commandKeyMask)) c = (UInt16)(c << 8 | c >> 8);
    else if (!(m & commandKeyMask)) return errNone;
    if (c != keyboardChr && c != keyboardAlphaChr && c != keyboardNumericChr) return errNone;
    if (KbdQueue(c == keyboardNumericChr ? kbdNumbersAndPunc : c == keyboardAlphaChr ? kbdAlpha : kbdDefault)) n->handled = true;
    return errNone;
}

/* 裝上：鎖住 code #1（關閉資料庫後仍留在記憶體）、保護資料庫、換掉系統呼叫。
   Install: lock code #1 so that it stays in memory after the database closes, protect the database, and replace
   the system call.
   可以在沒有全域變數的啟動（系統重設）裡呼叫。 / callable without globals (reset) */
static Err SysModeInstall(void)
{
    UInt16 card;
    LocalID id;
    MemHandle h;
    UInt32 v;
    Boolean notify = UseNotify();
    if (FtrGet(kCreator, kFtrOldKbd, &v) == errNone && v) return errNone;       /* 已經裝了 / already installed */
    if (SysCurAppDatabase(&card, &id) != errNone || !(h = DmGet1Resource('code', 1))) return dmErrCantFind;
    MemHandleLock(h);
    if (notify) {
        Err err = SysNotifyRegister(card, id, sysNotifyVirtualCharHandlingEvent, KbdNotify, sysNotifyNormalPriority, 0);
        if (err) { MemHandleUnlock(h); return err; }
    }
    DmDatabaseProtect(card, id, true);
    FtrSet(kCreator, kFtrCodeH, (UInt32)h);
    FtrSet(kCreator, kFtrDbId, (UInt32)id);
    FtrSet(kCreator, kFtrCard, card);
    FtrSet(kCreator, kFtrNotify, notify);
    if (notify) FtrSet(kCreator, kFtrOldKbd, 1);                /* 只表示裝上了 / just "installed" */
    else {
        FtrSet(kCreator, kFtrOldKbd, (UInt32)SysGetTrapAddress(sysTrapSysKeyboardDialog));
        SysSetTrapAddress(sysTrapSysKeyboardDialog, (void *)KbdStub);
    }
    return errNone;
}

/* 移除系統模式：取消通知或還原系統呼叫 / remove system mode: drop the notification or restore the system call */
static void SysModeRemove(void)
{
    UInt32 v = 0, id = 0, card = 0, notify = 0;
    if (FtrGet(kCreator, kFtrOldKbd, &v) != errNone || !v) return;
    FtrGet(kCreator, kFtrNotify, &notify);
    if (notify) {
        if (FtrGet(kCreator, kFtrDbId, &id) == errNone && FtrGet(kCreator, kFtrCard, &card) == errNone)
            SysNotifyUnregister((UInt16)card, (LocalID)id, sysNotifyVirtualCharHandlingEvent, sysNotifyNormalPriority);
    } else if (SysGetTrapAddress(sysTrapSysKeyboardDialog) == (void *)KbdStub)   /* 別人又換過就不動 / leave it if someone patched it later */
        SysSetTrapAddress(sysTrapSysKeyboardDialog, (void *)v);
    FtrUnregister(kCreator, kFtrOldKbd);
    if (FtrGet(kCreator, kFtrCodeH, &v) == errNone && v) MemHandleUnlock((MemHandle)v);
    FtrUnregister(kCreator, kFtrCodeH);
    if (FtrGet(kCreator, kFtrDbId, &id) == errNone && FtrGet(kCreator, kFtrCard, &card) == errNone)
        DmDatabaseProtect((UInt16)card, (LocalID)id, false);
}

/* 選單：開關系統模式 / menu command: switch system mode */
static void ToggleSysMode(App *a)
{
    if (!a->prefs.sysMode && SysModeInstall() != errNone) { FrmAlert(SysModeAlert); return; }
    if (a->prefs.sysMode) SysModeRemove();
    a->prefs.sysMode = (UInt8)!a->prefs.sysMode;
    FrmAlert(a->prefs.sysMode ? SysModeOnAlert : SysModeOffAlert);
}

/* 選單：大千 -> 倚天 26 鍵 -> 許氏 -> 大千（Graffiti 沒有數字列時用 26 鍵排列）/ cycle the layout */
static void NextLayout(App *a)
{
    static const char *const names[3] = { "standard", "ETen 26-key", "Hsu" };
    a->prefs.bpmflay = (UInt8)((a->prefs.bpmflay + 1) % 3);
    dos_ime_set_layout(&a->ime.dos, a->prefs.bpmflay);
    FrmCustomAlert(BpmfLayoutAlert, names[a->prefs.bpmflay], "", "");
}

/* 組字對話框的事件 / events of the input dialog */
static Boolean KbdHandler(EventType *e)
{
    App *a = GetApp();
    if (e->eType == ctlSelectEvent) {
        UInt16 id = e->data.ctlSelect.controlID;
        a->done = id == KbdDone ? kResDone : id == KbdAbc ? kResAbc : kResCancel;
        return true;
    }
    if (e->eType == frmOpenEvent) { FrmDrawForm(FrmGetActiveForm()); Draw(a); return true; }
    return MainHandler(e);                      /* 按鍵、選單、點底部列同記事本 / keys, menus and taps work as in the pad */
}

/* HandEra 330 是否在 1:1 模式。放大模式會把 160x160 的表單撐滿畫面，不能再置中；而 4.1 版在
 * 放大模式也可能回報 240 寬，所以要問模式，不能只看寬度。
 * Is a HandEra 330 in 1:1 mode?  When scaling, a 160x160 form fills the screen and must not be
 * centred; version 4.1 may report a width of 240 even then, so ask for the mode instead. */
static Boolean OneToOne(void)
{
    UInt32 v;
    UInt8 m[4];
    if (FtrGet('TRG ', 2, &v) != errNone) return true;
    m[0] = m[1] = 0xEE;                         /* 列舉可能佔 1 或 2 位元組 / an enum may take 1 or 2 bytes */
    /* VgaGetScreenMode(mode, rotation) */
    asm volatile("pea 2(%0)\n\tpea (%0)\n\tmove.w #0x200,%%d2\n\ttrap #15\n\tdc.w 0xA349\n\taddq.l #8,%%sp"
                 : : "a" (m) : "d0", "d1", "d2", "a0", "a1", "memory");
    return (m[1] == 0xEE ? m[0] : m[1]) == 1;
}

/* 子程序啟動：組字對話框，文字交回 KbdStub / sub-launch: dialog, text handed to KbdStub */
static void KbdLaunch(KbdParam *p)
{
    App *a;
    FormType *prev = FrmGetActiveForm(), *f;
    EventType e;
    Err err;
    UInt32 scrn;
    p->result = kResAbc;                        /* 失敗時改用原本的鍵盤 / fall back */
    if (AppStart() != errNone) { Cleanup(GetApp()); return; }
    a = GetApp();
    FtrSet(kCreator, kFtrBusy, 1);
    a->top = 14; a->bottom = 142; a->width = 160;   /* 全螢幕對話框，寬度剛好放下 12 欄鍵盤 / full-screen so the 12-column keyboard fits */
    f = FrmInitForm(KbdForm);
    if (a->utf8) FrmSetTitle(f, "dime (UTF-8)");
    /* AlphaSmart Dana（特徵 'WTAP' 2）自己會把 160x160 的表單置中，再移一次會位移兩倍
     * AlphaSmart Dana (feature 'WTAP' 2) centres 160x160 forms by itself; moving it too would shift it twice */
    if (FtrGet('WTAP', 2, &scrn) != errNone && OneToOne()) {   /* 大螢幕上把 160x160 的對話框放在中間 / centre the dialog on a wide display */
        Coord dw = 160, dh = 160;
        WinGetDisplayExtent(&dw, &dh);
        if (dw > 160) {
            RectangleType r;
            RctSetRectangle(&r, (Coord)((dw - 160) / 2), 0, 160, 160);
            WinSetBounds(FrmGetWindowHandle(f), &r);
        }
    }
    FrmSetActiveForm(f);
    FrmSetEventHandler(f, KbdHandler);
    FrmDrawForm(f);
    Draw(a);
    while (!a->done) {
        EvtGetEvent(&e, evtWaitForever);
        if (e.eType == appStopEvent) { EvtAddEventToQueue(&e); a->done = kResCancel; break; }   /* 留給原程式 / leave it for the application */
        if (SysHandleEvent(&e) || MenuHandleEvent(0, &e, &err)) continue;
        FrmDispatchEvent(&e);
    }
    FrmEraseForm(f);
    FrmDeleteForm(f);
    if (prev) FrmSetActiveForm(prev);
    p->result = a->done;
    if (a->done == kResDone) {
        ep_deactivate(&a->ime);
        if (a->pad.n) {
            MemHandle h;
            p->len = PadBytes(a, &h);
            if (h) {
                MemHandleSetOwner(h, 0);        /* 留給 KbdStub 插入後釋放 / KbdStub inserts and frees it */
                p->text = h;
            }
        }
    }
    InsPtEnable(false);                         /* 見 KbdStub / see KbdStub */
    FtrUnregister(kCreator, kFtrBusy);
    Cleanup(a);
}

/* 主事件迴圈 / main event loop */
static void EventLoop(void)
{
    EventType e;
    Err err;
    do {
        EvtGetEvent(&e, evtWaitForever);
        if (SysHandleEvent(&e) || MenuHandleEvent(0, &e, &err)) continue;
        if (e.eType == frmLoadEvent) {
            FormType *f = FrmInitForm(e.data.frmLoad.formID);
            App *a = GetApp();
            if (a->width != 160 || a->bottom != 160) {      /* 表單撐滿整個螢幕（只有大螢幕的 ROM 才會走到，都是 4.0 以上）/ fill a large screen; such ROMs are all 4.0 or later */
                RectangleType r;
                RctSetRectangle(&r, 0, 0, a->width, a->bottom);
                WinSetBounds(FrmGetWindowHandle(f), &r);
            }
            if (a->utf8) FrmSetTitle(f, "dime (UTF-8)");
            FrmSetActiveForm(f);
            FrmSetEventHandler(f, MainHandler);
            continue;
        }
        FrmDispatchEvent(&e);
    } while (e.eType != appStopEvent);
}

/* 各種啟動方式的入口 / entry point for every launch code */
UInt32 PilotMain(UInt16 cmd, MemPtr cmdPBP, UInt16 launchFlags)
{
    if (cmd == sysAppLaunchCmdNormalLaunch) {
        if (AppStart() == errNone) {
            FrmGotoForm(MainForm);
            EventLoop();
        }
        AppStop();
    } else if (cmd == kCmdKeyboard && (launchFlags & sysAppLaunchFlagNewGlobals)) {
        KbdLaunch((KbdParam *)cmdPBP);
    } else if (cmd == sysAppLaunchCmdSystemReset) { /* 重設後系統呼叫修補會消失：依偏好裝回 / patches are lost in a reset: reinstall if wanted */
        Prefs prefs;
        UInt16 size = sizeof(Prefs);
        MemSet(&prefs, sizeof prefs, 0);
        if (PrefGetAppPreferences(kCreator, 0, &prefs, &size, true) != noPreferenceFound && prefs.sysMode)
            SysModeInstall();
    }
    return 0;
}
