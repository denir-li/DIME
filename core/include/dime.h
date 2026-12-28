/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dime.h - DIME 公開 API 0.4（注音、查表、假名轉漢字、韓文）/ public API 0.4
 *
 * 【原則 / rules】
 *   - 核心不呼叫任何平台 API：沒有 malloc、檔案、中斷、螢幕。需要的只有兩件事，
 *     都由前端透過 dime_env 提供：讀字表（read）與「這個字能不能輸出」（can_output）。
 *   - 所有狀態都在呼叫端給的記憶體（dime_ctx）裡；核心沒有可寫的全域或 static 變數。
 *   - 進出核心的文字一律是 UTF-32（dime_char32）。轉成 Big5、UCS-2、UTF-8 是前端的事。
 *     字表裡的值存 UTF-16（位元組順序依目標平台，見 docs/TABLES.md）。
 *   - 輸入是「符號」不是掃描碼：注音符號、韓文字母（U+3131 起）、字根的 ASCII 鍵等。
 *     鍵盤配置（大千、倚天、兩套式……）由前端或 layout 表把按鍵轉成符號。
 *   - 指向核心內部的指標（preedit、候選字）在下一次呼叫會改變狀態的函式前有效。
 *
 *   - The core makes no platform calls: no malloc, files, interrupts or screen.
 *     The two things it needs come from the frontend through dime_env: reading a
 *     table (read) and asking whether a character can be delivered (can_output).
 *   - All state lives in memory supplied by the caller (dime_ctx); the core has no
 *     writable global or static variables.
 *   - Text crosses the interface as UTF-32 (dime_char32) only.  Converting it to
 *     Big5, UCS-2 or UTF-8 is the frontend's job.  Tables store UTF-16 in the byte
 *     order of the target; see docs/TABLES.md.
 *   - Input is symbols, not scan codes: Bopomofo symbols, Hangul jamo (from U+3131),
 *     ASCII radical keys.  The frontend, or a layout table, maps keys to symbols.
 *   - Pointers into the core (preedit, candidates) stay valid until the next call
 *     that can change its state.
 *
 * 【典型流程 / typical use】
 *     mem = 配置 dime_ctx_size() 位元組;          allocate that many bytes
 *     ctx = dime_init(mem, dime_ctx_size(), &env);
 *     dime_attach(ctx, TABLE_ID_DIC);            (PHRASE.DTB 等，前端自訂的編號 / ids are yours)
 *     dime_attach(ctx, TABLE_ID_ASC);            (聯想詞，掛在注音引擎上 / joins the phrase engine)
 *     dime_userdict_write(...); dime_userdict_end(ctx);   (載入學習表，可省略 / optional)
 *     每個按鍵 / for every key:
 *         r = dime_feed(ctx, DIME_EV_SYMBOL, 0x3105);       ㄅ
 *         if (r & DIME_R_COMMIT)  n = dime_take_commit(ctx, buf, max);  先送這些字 / deliver first
 *         if (!(r & DIME_R_CONSUMED)) 再把原本的按鍵交給應用程式 / then pass the key on
 *         if (r & (DIME_R_PREEDIT | DIME_R_CANDS | DIME_R_STATUS)) 重畫 / redraw
 * ========================================================================== */
#ifndef DIME_H
#define DIME_H

#include "dime_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 主版本 << 8 | 次版本。主版本是 0 時，次版本不同就可能不相容。
   0.4：DIME_EV_BPMFKEY、dime_set_bpmf_layout()、擴充字的 can_output 過濾、損壞字表的檢查。
   major<<8|minor; while major is 0, any minor change may be incompatible. */
#define DIME_API_VERSION  0x0004

/* ---------------------------------------------------------------------------
 * 編譯期上限（前端可在 include 前覆寫；dime_ctx 的大小由它們決定）
 * 核心和前端的每個原始檔都要用相同的值編譯，否則結構大小會不一致。
 * Compile-time limits; they size dime_ctx.  Values match DOSIME 2.3.  Build the core and
 * every frontend file with the same values, or the structures will not agree.
 * ------------------------------------------------------------------------- */
#ifndef DIME_MAX_SYL
#define DIME_MAX_SYL      20    /* 組字區最多音節 / syllables in the buffer */
#endif
#ifndef DIME_MAX_SPAN
#define DIME_MAX_SPAN     8     /* 一個詞最多音節 / syllables per word */
#endif
#ifndef DIME_MAX_CAND
#define DIME_MAX_CAND     72    /* 候選字總數 / candidates in a list */
#endif
#ifndef DIME_PAGE_MAX
#define DIME_PAGE_MAX     10    /* 每頁最多候選字 / candidates per page */
#endif
#ifndef DIME_CAND_LEN
#define DIME_CAND_LEN     8     /* 一個候選字最多幾個字 / characters per candidate */
#endif
#ifndef DIME_USR_MAX
#define DIME_USR_MAX      100   /* 學習表筆數 / learned-phrase entries */
#endif
#ifndef DIME_COMMIT_MAX
#define DIME_COMMIT_MAX   64    /* 待送出的字 / queued committed characters */
#endif
#ifndef DIME_MAX_TABLES
#define DIME_MAX_TABLES   6     /* 掛上的字表數（含聯想、轉換表）/ attached tables */
#endif
#define DIME_MAX_SEG      (DIME_MAX_SYL + 2)   /* preedit 段落 / preedit segments */
#define DIME_READ_MAX     4160  /* 單次 read 的最大長度 / largest single read */

#ifdef __cplusplus
struct dime_ctx;                        /* EPOC SDK 的 GCC 3.0 遇到 typedef struct x x; 會當掉 / that typedef crashes EPOC's GCC 3.0 */
#else
typedef struct dime_ctx dime_ctx;       /* 內容不公開 / opaque */
#endif

/* ---------------------------------------------------------------------------
 * 前端提供的環境 / environment supplied by the frontend
 *
 * dime_env 本身要在 ctx 的整個生命期內有效（核心只存指標）。EPOC 的 DLL 沒有
 * 可寫的靜態資料，所以請把它放在前端自己的物件裡，不要用可寫的全域變數。
 * dime_env must stay valid as long as the context, since the core keeps only a pointer.  An EPOC
 * DLL has no writable static data, so keep it inside an object of your own, not in a global.
 * ------------------------------------------------------------------------- */
typedef struct dime_env {
    void *user;                         /* 原封不動傳回給回呼 / passed back */

    /* 從字表 table 的位移 off 讀 len 位元組到 dst，成功回傳 0。
       table 是前端自訂的編號（DOS：XMS handle；PalmOS：資料庫；UEFI：記憶體位址表索引）。
       len <= DIME_READ_MAX，但讀取範圍可能跨過前端的分段邊界（例如 PalmOS 每筆
       記錄 64 KB），前端要自己拆成兩次讀。dst 不保證對齊。
       Read len bytes at off of table `table` into dst; 0 = ok.  A read may
       straddle the frontend's segment boundary; split it there. */
    int (*read)(void *user, dime_u16 table, dime_u32 off, dime_u16 len, void *dst);

    /* 這個字能不能輸出到目前的應用程式或顯示層。NULL = 都可以。
       用途：韓文音節不在 KS X 1001 時拆成字母；注音字表裡由 extphrase.py 加入的擴充字
       先問過才會出現。其他候選字不會過濾，請用符合平台字集的字表（--charset）。
       Can this character be delivered to the application or display layer?  NULL means yes for all.  Asked for Hangul syllables
       and for characters extphrase.py added to a phrase table; other candidates are not
       filtered, so build tables for the platform's character set (--charset). */
    dime_bool (*can_output)(void *user, dime_char32 c);
} dime_env;

/* ---------------------------------------------------------------------------
 * 回傳碼 / error codes (negative)
 * ------------------------------------------------------------------------- */
#define DIME_OK            0
#define DIME_E_NOMEM      (-1)  /* ctx 記憶體不夠 / buffer too small */
#define DIME_E_READ       (-2)  /* read 回呼失敗 / read callback failed */
#define DIME_E_FORMAT     (-3)  /* 字表格式、版本或位元組順序不對 / bad table */
#define DIME_E_FULL       (-4)  /* 字表數已滿 / too many tables */
#define DIME_E_NOTARGET   (-5)  /* 轉換表、聯想表沒有可以掛的引擎 / nothing to attach to */
#define DIME_E_CONFLICT   (-6)  /* 無法和已載入的引擎同時使用 / incompatible engines */
#define DIME_E_RANGE      (-7)  /* 參數超出範圍 / argument out of range */
#define DIME_E_UNSUPPORTED (-8) /* 字表格式正確，但這種引擎還沒實作 / engine not implemented yet */

/* ---------------------------------------------------------------------------
 * 初始化 / setup
 * ------------------------------------------------------------------------- */
/* ctx 最多需要的位元組數（依上面的編譯期上限，涵蓋所有引擎同時載入）。mem 至少要 4 位元組對齊，
   指標是 8 位元組的平台要 8 位元組（malloc 等配置函式都符合）。
   ctx 後面是 arena：掛上字表時才配置學習表與暫存區，所以只載入部分引擎時用不到這麼多；
   掛完所有字表後，dime_mem_used() 之後的記憶體前端可以收回（DOS 常駐程式靠它縮小）。
   Largest size a context can need: every engine attached, at the compile-time limits above.  mem
   needs 4-byte alignment, or 8 where pointers have 8 bytes; malloc and the like comply.  Behind the
   context lies an arena from which attaching a table takes the user dictionary and scratch space, so
   with fewer engines less is used.  After everything is attached, memory past dime_mem_used() may be
   given back; that is how the DOS resident part shrinks. */
dime_u32  dime_ctx_size(void);
dime_u32  dime_mem_used(const dime_ctx *ctx);

/* 在 mem 上建立 ctx；size 不夠或 env->read 是 NULL 時回傳 NULL。
   Build a context inside mem; NULL if too small. */
dime_ctx *dime_init(void *mem, dime_u32 size, const dime_env *env);

/* 掛上一個字表：核心以 env->read 讀表頭，依魔術字決定用途——
     注音詞庫 -> 新的注音引擎；聯想詞 -> 掛在注音引擎；
     .cin 表格 -> 新的表格引擎；轉換表（假名轉漢字、韓文漢字）-> 掛在前一個表格引擎。
   回傳 >= 0 的引擎編號（掛在別的引擎上時回傳那個引擎的編號），或 DIME_E_*。
   字表內容損壞時，核心不會讀寫超出自己的緩衝區，但轉換結果沒有意義。
   A damaged table gives meaningless results but never makes the core leave its buffers.
   Attach a table; the magic number in its header decides what it becomes: a phrase table makes a new
   Bopomofo engine and associated phrases join it; a .cin table makes a new table engine and a converter
   (kana-kanji, hanja) joins the previous one.  Returns the number of the engine created or joined, or a
   negative DIME_E_*. */
int       dime_attach(dime_ctx *ctx, dime_u16 table);

/* ---------------------------------------------------------------------------
 * 引擎 / engines
 * ------------------------------------------------------------------------- */
#define DIME_KIND_PHRASE   1    /* 注音詞庫（Viterbi 選詞）/ phrase engine */
#define DIME_KIND_TABLE    2    /* .cin 查表 / table lookup */
#define DIME_KIND_HANGUL   3    /* 韓文組字 / Hangul composition */

#define DIME_EF_AUTO       0x01 /* 鍵序唯一時自動送出 / auto commit */
#define DIME_EF_CASE       0x02 /* 分大小寫 / case-sensitive keys */
#define DIME_EF_CONVERT    0x04 /* 掛有轉換表 / has a converter */
#define DIME_EF_ASSOC      0x08 /* 掛有聯想詞 / has associations */

typedef struct dime_engine_info {
    dime_u8     kind;           /* DIME_KIND_* */
    dime_u8     flags;          /* DIME_EF_* */
    dime_u8     nsel;           /* 字表指定的選字鍵數（0 = 前端自訂）/ %selkey count */
    dime_u8     label_len;
    dime_char32 selkeys[DIME_PAGE_MAX];  /* %selkey；前端用來判斷哪些鍵是選字 / keys that pick a candidate */
    dime_char32 label[8];       /* 名稱，例如「倉頡」（括號由前端畫）/ name; the frontend adds brackets */
} dime_engine_info;

/* 引擎編號是 0 到 count-1，依掛上的順序。info_get 填好 *out 並回傳 DIME_OK；編號不對回傳 DIME_E_RANGE。
   Engines are numbered 0 to count-1 in the order they were attached.  info_get fills *out and
   returns DIME_OK, or DIME_E_RANGE for a bad number. */
dime_u8   dime_engine_count(const dime_ctx *ctx);
int       dime_engine_info_get(const dime_ctx *ctx, dime_u8 engine, dime_engine_info *out);

/* 切換引擎：目前的組字先送出（回傳 DIME_R_* 旗標，可能含 DIME_R_COMMIT）。
   Switch engines; the current composition is committed first. */
dime_u16  dime_set_engine(dime_ctx *ctx, dime_u8 engine);
dime_u8   dime_get_engine(const dime_ctx *ctx);

/* ---------------------------------------------------------------------------
 * 輸入 / input
 *
 * dime_feed(ctx, type, c)：
 *   DIME_EV_SYMBOL   c = 符號：注音符號 U+3105–U+3129、聲調 U+02CA U+02C7 U+02CB U+02D9；
 *                    韓文相容字母 U+3131–U+3163；表格引擎則是字根鍵（通常是 ASCII）。
 *   DIME_EV_KEY      c = DIME_KEY_*（編輯、選字、翻頁）。
 *   DIME_EV_LITERAL  c = 要直接輸出的字（例如全形標點）：先送出組字，再送出 c。
 *   DIME_EV_OTHER    與輸入法無關的按鍵：有組字就先送出，按鍵本身不用（回傳不含
 *                    CONSUMED），前端在送出字之後把原按鍵交給應用程式。
 *                    c = 0 一般鍵（Ctrl／Alt 組合、Shift+字母……）；
 *                    c = DIME_OTHER_NAV 導覽或功能鍵（F1、Delete……）：還沒有任何
 *                    音節時不動輸入中的注音，原樣放行。
 * 選字清單（DIME_CL_SELECT）開著時，所有事件都會被用掉；選字鍵由前端判斷後呼叫
 * dime_select（DIME_CL_ASSOC 時其他事件會先關掉清單再照常處理）。
 *
 *   DIME_EV_SYMBOL   c = a symbol: Bopomofo U+3105-U+3129 and the tone marks U+02CA U+02C7
 *                    U+02CB U+02D9; Hangul compatibility jamo U+3131-U+3163; for table engines
 *                    the radical key, normally ASCII.
 *   DIME_EV_KEY      c = DIME_KEY_*: editing, selecting, paging.
 *   DIME_EV_LITERAL  c = a character to deliver as it is, such as full-width punctuation; the
 *                    composition is committed first.
 *   DIME_EV_OTHER    a key the input method has no use for.  Any composition is committed and
 *                    the key itself is left alone (no CONSUMED), so the frontend delivers the
 *                    text and then passes the key on.  c = 0 for ordinary keys (Ctrl and Alt
 *                    combinations, Shift+letter); c = DIME_OTHER_NAV for navigation and function
 *                    keys, which do not disturb a syllable being typed while the buffer is empty.
 * While a DIME_CL_SELECT list is open every event is consumed; the frontend maps its selection
 * keys to dime_select().  A DIME_CL_ASSOC list closes on other events, which then act as usual.
 * ------------------------------------------------------------------------- */
#define DIME_EV_SYMBOL     1
#define DIME_EV_KEY        2
#define DIME_EV_LITERAL    3
#define DIME_EV_OTHER      4
#define DIME_EV_BPMFKEY      5    /* c = ASCII 鍵；注音引擎依 dime_set_bpmf_layout 的鍵盤排列解讀
                                   （一鍵多符號時由核心依組字狀態判斷）；其他引擎當成 DIME_EV_SYMBOL。
                                   c = an ASCII key, read through the layout chosen with
                                   dime_set_bpmf_layout; the core settles keys that carry several
                                   symbols.  Other engines treat it as DIME_EV_SYMBOL. */

#define DIME_OTHER_NAV     1    /* DIME_EV_OTHER 的 c：導覽／功能鍵 / navigation key */

#define DIME_KEY_SPACE     1    /* 一聲／選字／轉換 / first tone, list, convert */
#define DIME_KEY_ENTER     2    /* 送出組字；清單開著時選本頁第一個 / commit, or take the first on the page */
#define DIME_KEY_ESC       3    /* 取消輸入中的注音、組字或清單 / cancel what is pending */
#define DIME_KEY_BACKSPACE 4    /* 刪掉前一個成分或音節 / delete backwards */
#define DIME_KEY_LEFT      5
#define DIME_KEY_RIGHT     6
#define DIME_KEY_UP        7
#define DIME_KEY_DOWN      8
#define DIME_KEY_HOME      9
#define DIME_KEY_END       10
#define DIME_KEY_PGUP      11
#define DIME_KEY_PGDN      12
#define DIME_KEY_CONVERT   13   /* 韓文漢字轉換（DOSIME 的 F9）/ hanja conversion */
/* 查表引擎的 DIME_EV_SYMBOL 是字根鍵的 ASCII（大小寫照原樣，核心依字表決定要不要轉小寫）；
   韓文引擎的 DIME_EV_SYMBOL 是相容字母 U+3131–U+3163（Shift 的雙子音由前端的配置決定）。
   For table engines DIME_EV_SYMBOL carries the raw ASCII key; for Hangul a
   compatibility jamo (the layout, Shift included, belongs to the frontend). */
#define DIME_KEY_ADD_PHRASE_2 0x20  /* + (n-2)：游標前 n 字加成自訂詞，n = 2..8 / Alt+n */

/* dime_feed 等函式回傳的旗標 / result flags
   PREEDIT／CANDS／STATUS 目前是保守地設定（按鍵被用掉或有字送出就全設），
   前端照著重畫即可。
   PREEDIT, CANDS and STATUS are set conservatively for now: all of them whenever a key was used or text
   committed.  Just redraw when they are set. */
#define DIME_R_CONSUMED    0x01 /* 按鍵用掉了；沒有這個旗標就要把原按鍵交給程式 / used; if clear, pass the key on */
#define DIME_R_COMMIT      0x02 /* 有待送出的字：一定要在原按鍵之前送 / text first */
#define DIME_R_PREEDIT     0x04 /* 組字區變了 / preedit changed */
#define DIME_R_CANDS       0x08 /* 候選清單開、關或換頁 / candidate list changed */
#define DIME_R_STATUS      0x10 /* 有狀態訊息 / status message changed */

/* 送入一個事件，回傳 DIME_R_* 旗標的組合。沒有掛上任何引擎時回傳 0（按鍵原樣放行）。
   Feed one event; returns a combination of DIME_R_* flags, or 0 when no engine is attached,
   so that the key passes through. */
dime_u16  dime_feed(dime_ctx *ctx, dime_u8 type, dime_char32 c);

/* 注音鍵盤排列（DIME_EV_BPMFKEY 用）。倚天 26 鍵與許氏只用 a–z，一鍵多符號的規則：
   1. 音節是空的當聲母（或介音），已有聲母／介音就當韻母或聲調；
   2. ㄐ/ㄓ、ㄑ/ㄔ（倚天 ㄑ/ㄍ）、ㄒ/ㄕ 共用的鍵：後面接ㄧ或ㄩ用ㄐㄑㄒ，否則用另一個；
   3. 結束音節時只剩不能單獨成音的聲母（ㄇ、ㄋ、ㄌ、ㄍ……），改成同鍵的韻母（ㄢ、ㄣ、ㄦ、ㄜ……）；
   4. ㄗ/ㄟ、ㄘ/ㄝ、ㄘ/ㄟ 這種兩邊都能單獨成音的，單獨時當聲母。
   傳回原本的排列；不認得的編號不處理。
   Bopomofo layouts for DIME_EV_BPMFKEY.  ETen 26 and Hsu use a-z only, so keys carry several
   symbols, told apart by the pending syllable:
   1. in an empty syllable a key is an initial (or medial); after one it is a final or a tone;
   2. keys shared by palatals and others (ㄐ/ㄓ, ㄑ/ㄔ or ㄑ/ㄍ, ㄒ/ㄕ) are palatal before ㄧ or ㄩ;
   3. if only an initial that cannot stand alone is left at the end (ㄇ ㄋ ㄌ ㄍ ...), it becomes the
      final on the same key (ㄢ ㄣ ㄦ ㄜ ...);
   4. where both readings can stand alone (ㄗ/ㄟ, ㄘ/ㄝ, ㄘ/ㄟ), the initial wins.
   Returns the previous layout; an unknown id is ignored. */
#define DIME_BPMF_DACHEN     0    /* 大千（標準）/ standard */
#define DIME_BPMF_ETEN26     1    /* 倚天 26 鍵 / ETen 26-key */
#define DIME_BPMF_HSU        2    /* 許氏 / Hsu */
dime_u8   dime_set_bpmf_layout(dime_ctx *ctx, dime_u8 layout);

/* 選第 index 個候選字（全部清單中的序號，不是本頁序號）。
   Select candidate `index` (absolute, not per page). */
dime_u16  dime_select(dime_ctx *ctx, dime_u16 index);

/* 送出目前的組字（切換中英、切換引擎、失去焦點時用）。
   Commit the whole composition: before switching language or engine, or on losing focus. */
dime_u16  dime_commit(dime_ctx *ctx);

/* 丟棄組字與候選清單，不送出（學習表保留）。
   Drop the composition and any list without committing; the user dictionary is kept. */
void      dime_reset(dime_ctx *ctx);

/* 取出待送出的字，最多 max 個，回傳個數；取完才會清掉 DIME_R_COMMIT 狀態。
   Take up to max committed characters; returns how many. */
dime_u16  dime_take_commit(dime_ctx *ctx, dime_char32 *dst, dime_u16 max);

/* ---------------------------------------------------------------------------
 * 組字區 / preedit
 *
 * 文字分成段落：注音引擎的每個詞（Viterbi 切出來的）是一段，打到一半的注音
 * 或字根是一段。Haiku 的 inline 組字可以直接用段落畫底線，DOS 第 26 列只需要
 * text 與 caret。
 * Segments are the words picked by the walk plus the raw part being typed;
 * enough for inline composition (Haiku) and for a status line (DOS).
 * ------------------------------------------------------------------------- */
#define DIME_SEG_WORD      0    /* 已選出的詞 / a converted word */
#define DIME_SEG_RAW       1    /* 輸入中的注音、字根或讀音 / raw input */
#define DIME_SEG_ACTIVE    2    /* 候選清單所屬的段落 / the segment being chosen */
#define DIME_SEG_FIXED     0x80 /* 旗標：使用者選過的詞 / flag: user-chosen word */

typedef struct dime_seg {
    dime_u16 start, len;        /* 以字為單位 / in characters */
    dime_u8  kind;              /* DIME_SEG_*，可 | DIME_SEG_FIXED / may include it */
} dime_seg;

typedef struct dime_preedit {
    const dime_char32 *text;    /* 指向 ctx 內部 / points into ctx */
    dime_u16 len;
    dime_u16 caret;             /* 游標在第幾個字之前 / caret before this char */
    dime_u8  nseg;
    dime_seg seg[DIME_MAX_SEG];
} dime_preedit;

/* 目前的組字內容。*out 是複本，但 text 指向 ctx 內部，下一次改變狀態的呼叫後就失效。
   The current composition.  *out is a copy, but text points into ctx and is stale after the
   next call that changes state. */
void      dime_get_preedit(const dime_ctx *ctx, dime_preedit *out);

/* ---------------------------------------------------------------------------
 * 候選字 / candidates
 * ------------------------------------------------------------------------- */
#define DIME_CL_NONE       0    /* 沒有清單 / no list */
#define DIME_CL_SELECT     1    /* 選字 / choose a word */
#define DIME_CL_ASSOC      2    /* 聯想詞 / associated phrases */
#define DIME_CL_CONVERT    3    /* 假名轉漢字 / kana-kanji */
#define DIME_CL_HANJA      4    /* 韓文漢字 / hanja */

typedef struct dime_cands {
    dime_u8  kind;              /* DIME_CL_* */
    dime_u8  count;             /* 本頁筆數 / on this page */
    dime_u16 total;             /* 全部筆數 / in the whole list */
    dime_u16 first;             /* 本頁第一筆的序號 / index of the first on this page */
    dime_u8  page_size;
    dime_u8  label_len;         /* 字表指定的清單標籤（例如「候補」）；0 = 前端依 kind 自訂 / list label from the table, 0 = your own */
    dime_u8  reading_len;       /* 正在轉換的讀音（假名轉漢字）/ reading being converted */
    const dime_char32 *label;
    const dime_char32 *reading;
} dime_cands;

/* 目前的候選清單（沒有時 kind = DIME_CL_NONE、total = 0）；各候選字用 dime_candidate 取得。
   The current list; kind is DIME_CL_NONE and total 0 when there is none.  Fetch the entries
   with dime_candidate. */
void      dime_get_candidates(const dime_ctx *ctx, dime_cands *out);

/* 第 index 筆的文字（指向 ctx 內部），*len 為字數；超出範圍回傳 NULL。
   Text of candidate `index`, counted over the whole list; points into ctx, *len receives the
   number of characters.  NULL when out of range. */
const dime_char32 *dime_candidate(const dime_ctx *ctx, dime_u16 index, dime_u8 *len);

/* 每頁筆數，1..DIME_PAGE_MAX，預設 DIME_PAGE_MAX；改了會回到第一頁。表格引擎通常設成 dime_engine_info 的 nsel。
   Page size, 1..DIME_PAGE_MAX (the default); changing it returns to the first page.  Table
   engines normally want nsel from dime_engine_info. */
int       dime_set_page_size(dime_ctx *ctx, dime_u8 n);

/* ---------------------------------------------------------------------------
 * 狀態訊息 / status
 * ------------------------------------------------------------------------- */
#define DIME_ST_NONE         0
#define DIME_ST_PHRASE_ADDED 1  /* 已加入自訂詞（text = 那個詞）/ phrase added */

/* 最近一次事件的狀態訊息，下一個事件會清掉；text、len 可以是 NULL。
   Message from the last event, cleared by the next one.  text and len may be NULL. */
dime_u8   dime_get_status(const dime_ctx *ctx, const dime_char32 **text, dime_u8 *len);

/* ---------------------------------------------------------------------------
 * 學習表 / user dictionary
 *
 * 序列化格式與平台無關（固定 little-endian、值存 UTF-32），前端只負責存檔。
 * 以位移分段讀寫，所以 DOS 常駐區不需要整塊緩衝區。
 * Platform-independent byte stream; read and written in pieces so that a
 * TSR needs no buffer for the whole thing.
 * ------------------------------------------------------------------------- */
/* dirty：上次讀到結尾之後又有變動，需要存檔。bytes：序列化後的長度。
   read：從位移 off 起讀 n 位元組，回傳實際讀到的長度；讀完最後一個位元組就清掉 dirty。
   dirty: changed since it was last read to the end, so it needs saving.  bytes: serialized
   length.  read: n bytes from offset off, returning the number copied; reading the last byte
   clears dirty. */
dime_bool dime_userdict_dirty(const dime_ctx *ctx);
dime_u32  dime_userdict_bytes(const dime_ctx *ctx);          /* 0 = 沒有東西可存 / nothing to save */
dime_u16  dime_userdict_read(dime_ctx *ctx, dime_u32 off, void *dst, dime_u16 n);
/* off = 0 開始一次新的載入；依序寫完後呼叫 dime_userdict_end 驗證並套用。
   資料暫存在 ctx 的暫存區，所以只能在沒有組字時（例如剛初始化）呼叫。
   off = 0 starts a new load; write in order, then call dime_userdict_end, which checks and
   applies the data.  It is staged in the scratch area, so call these only while nothing is
   being composed, for instance right after dime_init and dime_attach. */
int       dime_userdict_write(dime_ctx *ctx, dime_u32 off, const void *src, dime_u16 n);
int       dime_userdict_end(dime_ctx *ctx);

#ifdef __cplusplus
}
#endif

#endif /* DIME_H */
