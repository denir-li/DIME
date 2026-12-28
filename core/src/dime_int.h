/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dime_int.h - DIME 內部定義（前端不要 include）/ internal definitions
 *
 * dime_ctx 的完整內容。所有可寫狀態都在這裡，核心沒有可寫的全域或 static 變數。
 * 分成三塊：
 *   - 共同區：字表、引擎清單、候選字、commit 佇列、preedit、狀態訊息；
 *   - 持久區：注音引擎的學習表（切換引擎不清掉）；
 *   - 暫存區（ctx->scr）：只給目前的引擎用，切換引擎時先送出組字再清掉。
 * The whole of dime_ctx.  All writable state is here; the core has no writable global or
 * static variables.  Three parts:
 *   - common: tables, engine list, candidates, commit queue, preedit, status message;
 *   - persistent: the phrase engine's user dictionary, kept when engines are switched;
 *   - scratch (ctx->scr): used by the current engine only.  Switching engines commits the
 *     composition and then clears it.
 * ========================================================================== */
#ifndef DIME_INT_H
#define DIME_INT_H

#include "dime.h"
/* 不用 <stddef.h>（EPOC 用 -nostdinc），也不減 NULL（新版 clang 會擋）：以非零的假位址計算。
   No <stddef.h> (EPOC builds with -nostdinc) and no NULL subtraction (newer clang). */
#define DIME_OFFSETOF(t, m) ((dime_u16)((const char *)&((t *)16)->m - (const char *)16))

#define DIME_NOVR       10      /* 使用者選字數 / user choices (overrides) */
#define DIME_CHUNK      4096    /* 群組掃描緩衝區 / group scan buffer */
#define DIME_OVRSCORE   30000   /* 使用者選字的分數 / score of a user choice */
#define DIME_OUT_MAX    (DIME_MAX_SYL + 8)      /* 組字結果最多幾個字 / chars */
#define DIME_PRE_MAX    (DIME_OUT_MAX + 4)      /* preedit 文字 / preedit chars */
#define DIME_MAX_ENG    5       /* 注音 1 + 表格 4 / engines */
#define DIME_RB_MAX     32      /* 假名讀音緩衝區（字）/ kana reading buffer */
#define DIME_MAXKEY     16      /* 查表鍵最長位元組數 / longest table key */
#define DIME_MZ_N       24      /* Mozc 一次分詞最多幾個假名 / kana per pass */
#define DIME_MZ_BLK     1024    /* Mozc 表的區塊大小 / block size of a Mozc table */
#define DIME_NONE16     0xFFFFu
#define DIME_NONE32     ((dime_i32)(-2147483647L - 1))  /* 到不了的分數 / unreachable score */

/* Unicode 常數 / code points */
#define DIME_U_QMARK    0xFF1Fu /* ？ 沒有字時的佔位 / placeholder */

/* ---- 字表 / attached tables ----
   種類和旗標就是檔案裡的值，見 docs/TABLES.md。
   Kinds and flags are the values stored in the file; see docs/TABLES.md. */
#define DIME_TK_PHRASE  1       /* 注音詞庫 / phrase table */
#define DIME_TK_ASSOC   2       /* 聯想詞 / associated phrases */
#define DIME_TK_TABLE   3       /* .cin 表格、轉換表、韓文（旗標區分）/ lookup tables */
#define DIME_TK_MOZC    4       /* 有詞頻的轉換表 / cost-based conversion table */
#define DIME_TF_AUTO    1       /* 鍵序唯一時自動送出 / commit when the keys are unique */
#define DIME_TF_CASE    2       /* 分大小寫 / case-sensitive */
#define DIME_TF_CONV    4       /* 轉換表 / converter for the previous engine */
#define DIME_TF_HANGUL  16      /* 韓文兩套式 / Hangul 2-beolsik */

typedef struct dime_tab {
    dime_u16 id;                /* 前端的字表編號 / frontend table id */
    dime_u8  kind;              /* DIME_TK_* */
    dime_u8  big;               /* 1 = 大端序 / big-endian */
    dime_u8  K, flags, keytype, nsel;   /* 查表：鍵長、DIME_TF_*、鍵種類、選字鍵數 / lookup: key length, flags, key type, selection keys */
    dime_u8  p[6];              /* Mozc：NC、BOS、EOS、未知詞左右類別、成本 / class count, BOS, EOS, unknown word's left, right, cost */
    dime_u32 a, b, c, d;        /* 表頭 +16 起的四個 u32，意義依種類 / the four u32 at +16, by kind:
                                   phrase：索引、記錄區 / index, records；
                                   assoc：索引、筆數、資料區、資料大小 / index, count, data, data size；
                                   table：條目數、條目區、值區、值區大小 / count, entries, values, size；
                                   mozc：區塊數、區塊索引、區塊區、矩陣 / blocks, block index, block area, matrix */
    dime_i16 xscore;            /* phrase：分數低於它的是擴充字；0 = 沒有 / extension characters score below it */
} dime_tab;

/* ---- 引擎 / engines ---- */
typedef struct dime_eng {
    dime_u8  kind;              /* DIME_KIND_* */
    dime_u8  flags;             /* DIME_EF_* */
    dime_u8  tab;               /* 主字表在 tabs[] 的索引 / main table */
    dime_u8  aux;               /* 聯想或轉換表，0xFF = 沒有 / aux table */
} dime_eng;

/* ---- 注音引擎的結構 / phrase engine structures ----
   格子 nodes[i][l-1] 是從第 i 個音節開始、長 l 個音節的最佳詞。
   nodes[i][l-1] is the best word that starts at syllable i and spans l syllables. */
typedef struct dime_node {      /* 格子一格 / lattice slot */
    dime_i16 score;
    dime_u8  vlen;              /* 值的 UTF-16 單位數，或學習表的字數 / UTF-16 units, or characters if from the user table */
    dime_u8  flags;             /* DIME_NF_* */
    dime_u32 val;               /* 字表位移，或（DIME_NF_USR）學習表索引 / table offset, or a user table index */
} dime_node;
#define DIME_NF_WORD    1       /* 有詞 / has a word */
#define DIME_NF_OVR     2       /* 使用者選字 / user choice applied */
#define DIME_NF_USR     4       /* 值在學習表 / value in the user table */
#define DIME_NF_AGREE   8       /* 已選到和學習一致的值 / agreeing value */

typedef struct dime_ovr {       /* 使用者選字：起點、音節數、字數；i = 0xFF 空位 / user choice: start, span, chars; 0xFF = free */
    dime_u8  i, l, vlen, pad;
    dime_char32 v[DIME_CAND_LEN];
} dime_ovr;

typedef struct dime_cand {
    dime_u8  i, l, vlen, pad;   /* 起點音節、音節數、字數 / start, span, chars */
    dime_char32 v[DIME_CAND_LEN];
} dime_cand;

typedef struct dime_usr {       /* 學習表一筆 / learned or added phrase */
    dime_u8  len;               /* 音節數 / syllables */
    dime_u8  vlen;              /* 字數 / characters */
    dime_u8  type;              /* 0 學過的詞 learned, 1 自訂詞 added */
    dime_u8  pad;
    dime_u16 phones[DIME_MAX_SPAN];
    dime_char32 v[DIME_CAND_LEN];
} dime_usr;

/* 注音引擎的暫存區 / phrase engine scratch */
typedef struct dime_ph_scratch {
    dime_node nodes[DIME_MAX_SYL][DIME_MAX_SPAN];
    dime_i32  vscore[DIME_MAX_SYL + 1];
    dime_u8   vfrom[DIME_MAX_SYL + 1], vlen[DIME_MAX_SYL + 1];
    dime_u16  b_i, b_p;         /* 掃描中的起點、游標音節 / scan start, cursor */
    dime_u8   chunk[DIME_CHUNK + 64];
} dime_ph_scratch;

/* 查表引擎（.cin、假名轉漢字、Mozc）的暫存區 / table engine scratch */
typedef struct dime_tb_scratch {
    dime_u8  ent[DIME_MAXKEY + 4];          /* 一個條目 / one entry */
    dime_u8  kbuf[DIME_MAXKEY];
    dime_u16 best[DIME_RB_MAX + 1];         /* 自動分詞：從 i 到結尾的最小成本 / segmentation: least cost from i to the end */
    dime_u8  len[DIME_RB_MAX + 1], typ[DIME_RB_MAX + 1];    /* 從 i 起那一段的長度、種類 S_* / its first piece */
    dime_u8  mz_L, mz_j, mz_ready;          /* Mozc 第一段的長度、候選序號，矩陣讀好了沒 / first piece, its entry, matrix loaded */
    dime_u32 mz_cur;                        /* 緩衝區裡的區塊 / cached block */
    dime_u16 F[(DIME_MZ_N + 1) * 64];       /* 向後 Viterbi / backward Viterbi */
    dime_u8  M[64 * 64];                    /* 連接成本 / connection costs */
    dime_u8  blk[DIME_MZ_BLK];
} dime_tb_scratch;

/* 一個詞（walk 的結果）/ one word of the walk */
typedef struct dime_word {
    dime_u8  from, len;         /* 音節；len 0 = 佔位的「？」 / syllables; 0 = the placeholder */
    dime_u8  start, n;          /* 在 out 的字 / chars in out */
    dime_u8  fixed;             /* 使用者選過 / user-chosen */
} dime_word;

struct dime_ctx {
    const dime_env *env;
    dime_u32 magic;             /* 'DIME'：防呆 / sanity */

    /* 字表與引擎 / tables and engines */
    dime_u8  ntab, neng, cureng, page_size;
    dime_tab tabs[DIME_MAX_TABLES];
    dime_eng eng[DIME_MAX_ENG];

    /* 候選字清單（所有引擎共用）/ candidate list */
    dime_u8  clkind;            /* DIME_CL_* */
    dime_u16 ncand, cpage;      /* 筆數、目前頁 / entries, current page */
    dime_cand cands[DIME_MAX_CAND];

    /* commit 佇列 / committed characters */
    dime_u16 qn;
    dime_char32 q[DIME_COMMIT_MAX];
    dime_char32 lastch;         /* 最後送出的字（聯想用）/ last committed char */

    /* 清單的標籤與轉換中的讀音（查表引擎）/ list label, reading being converted */
    dime_u8  cllabel_len;
    dime_char32 cllabel[8];

    /* 狀態訊息 / status */
    dime_u8  status, msglen;
    dime_char32 msg[DIME_CAND_LEN];

    /* preedit（每次狀態改變後重建）/ rebuilt after every change */
    dime_preedit pe;
    dime_char32 petext[DIME_PRE_MAX];

    /* ---- 注音引擎：持久區 / phrase engine, persistent ---- */
    dime_u16 nusr;
    dime_u8  udirty;
    dime_usr *usr;                          /* 在 arena 裡，掛上詞庫時才配置 / in the arena */
    dime_u32 uload;             /* 學習表載入中已收到的位元組 / bytes received */

    /* ---- 注音引擎：組字狀態 / phrase engine, composition ---- */
    dime_u16 nsyl, cursor;                  /* 音節數、游標在第幾個音節之前 / syllables, cursor before this one */
    dime_u16 phones[DIME_MAX_SYL];          /* 各音節的碼 / syllable codes */
    dime_u8  p_comp[3], p_stk[3], p_n;      /* 輸入中的聲、介、韻，打入的順序，個數 / pending parts, typing order, count */
    dime_u8  bpmf_lay, bpmf_ikey;               /* 鍵盤排列、設定聲母的鍵（0 = 不是 BPMFKEY）/ layout, key that set the initial */
    dime_ovr ovrs[DIME_NOVR];
    dime_u16 outlen;
    dime_char32 out[DIME_OUT_MAX];          /* 目前選出的文字 / the text chosen so far */
    dime_u8  syloff[DIME_MAX_SYL + 1];      /* 音節在 out 的字位移 / char offsets */
    dime_u8  nword;
    dime_word words[DIME_MAX_SYL];          /* out 由這些詞組成 / the words out consists of */

    /* ---- 查表引擎與韓文 / table engines and Hangul ---- */
    dime_u8  tkey[12], tn;                  /* 輸入中的鍵 / keys typed */
    dime_u8  rbl, convlen, convc;           /* 讀音字數、轉換中的段落長度、清單是轉換結果 / reading length, piece being converted, list holds conversions */
    dime_char32 rbuf[DIME_RB_MAX];          /* 假名讀音 / kana reading */
    dime_u8  hg_l, hg_v, hg_t, hg_hn;       /* 組字中的初聲、中聲、終聲 / pending syllable */
    dime_u8  hg_hist[8][3];                 /* Backspace 用 / undo stack */

    /* ---- arena：ctx 後面的記憶體（呼叫端給的 mem 剩下的部分）----
       前段是持久配置（注音的學習表），後面接暫存區；暫存區大小 = 已掛上的引擎裡最大的需求。
       Arena = the caller's memory after this struct: persistent allocations
       first (the user table), then the scratch area sized for the largest
       need among the attached engines. */
    dime_u8  *arena, *scr;
    dime_u32 arena_size, arena_used;        /* 總長、持久配置用掉的 / total, persistent part */
    dime_u16 scr_need;                      /* 暫存區大小 / scratch size */
};

#define DIME_ALIGN4(n)   (((n) + 3) & ~(dime_u32)3)
#define DIME_TB_BASE     DIME_OFFSETOF(dime_tb_scratch, F)   /* 沒有 Mozc 時的暫存需求 / scratch needed without Mozc */

/* ---- dime_util.c：小工具 / helpers ---- */
dime_u16 dime_rd16(const dime_u8 *p, dime_u8 big);
dime_u32 dime_rd32(const dime_u8 *p, dime_u8 big);
void     dime_wr16le(dime_u8 *p, dime_u16 v);
void     dime_wr32le(dime_u8 *p, dime_u32 v);
void     dime_memcpy(void *d, const void *s, dime_u16 n);
void     dime_memset(void *d, dime_u8 v, dime_u16 n);
int      dime_memcmp(const void *a, const void *b, dime_u16 n);
int      dime_c32eq(const dime_char32 *a, const dime_char32 *b, dime_u8 n);
dime_u32 dime_mul32x16(dime_u32 a, dime_u16 b);
/* UTF-16（位元組，依位元組順序）-> UTF-32；回傳字數，最多 max 個。
   UTF-16 bytes -> UTF-32 chars; returns the count (at most max). */
dime_u8  dime_utf16_decode(const dime_u8 *src, dime_u16 units, dime_u8 big,
                           dime_char32 *dst, dime_u8 max);
/* 讀字表；0 = 成功 / read from a table, 0 = ok */
int      dime_read(dime_ctx *ctx, const dime_tab *t, dime_u32 off, dime_u16 len, void *dst);

/* ---- dime.c（共同）/ common ---- */
void     dime_enq(dime_ctx *ctx, dime_char32 c);
void     dime_cands_add(dime_ctx *ctx, dime_u8 i, dime_u8 l, dime_u8 n, const dime_char32 *v);
int      dime_arena_alloc(dime_ctx *ctx, dime_u32 size, void **out);
int      dime_scratch_need(dime_ctx *ctx, dime_u32 need);

/* ---- 引擎的介面 / engine interface ----
   兩個引擎有同一組函式，由 dime.c 依目前引擎的種類呼叫：feed 處理事件、select 選候選字、
   commit 送出、reset 丟棄、preedit 重建組字內容。
   Both engines offer the same set, called by dime.c for the current engine: feed handles an event,
   select picks a candidate, commit delivers, reset discards, preedit rebuilds the composition. */

/* ---- dime_phrase.c：注音 / Bopomofo ---- */
int      dime_ph_attach_dict(dime_ctx *ctx, dime_u8 tab);
dime_u16 dime_ph_feed(dime_ctx *ctx, dime_u8 type, dime_char32 c);
dime_u16 dime_ph_select(dime_ctx *ctx, dime_u16 index);
void     dime_ph_commit(dime_ctx *ctx);
void     dime_ph_reset(dime_ctx *ctx);
void     dime_ph_preedit(dime_ctx *ctx);
dime_bool dime_ph_busy(const dime_ctx *ctx);

/* ---- dime_table.c：查表、假名、韓文 / tables, kana, Hangul ---- */
int      dime_tb_attach(dime_ctx *ctx, dime_u8 tab);
void     dime_tb_enter(dime_ctx *ctx);
dime_u16 dime_tb_feed(dime_ctx *ctx, dime_u8 type, dime_char32 c);
dime_u16 dime_tb_select(dime_ctx *ctx, dime_u16 index);
void     dime_tb_commit(dime_ctx *ctx);
void     dime_tb_reset(dime_ctx *ctx);
void     dime_tb_preedit(dime_ctx *ctx);
int      dime_tb_info(const dime_ctx *ctx, const dime_eng *e, dime_engine_info *out);

#endif /* DIME_INT_H */
