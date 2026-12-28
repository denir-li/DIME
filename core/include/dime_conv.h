/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dime_conv.h - 漢字轉碼：字元編碼、繁簡、日本新字體
 *               text conversion: character encodings, traditional / simplified
 *               Chinese and Japanese shinjitai
 *
 * 和輸入法核心（dime.h）互不相依，規則相同：不呼叫平台 API、不用 malloc、沒有可寫的全域變數。
 * 文字一律先解碼成 UTF-32，做字形轉換，再編碼成目標格式，所以不必替每一對編碼各做一張表。
 * 表格（.DCT）由 tools/mkconv.py 產生，格式見 docs/CONV.md，各平台共用（不分位元組順序）。
 * Independent of the input method core (dime.h) but under the same rules: no platform calls,
 * no malloc, no writable globals.  Text is decoded to UTF-32, converted between scripts, and
 * encoded again, so no table is needed for each pair of encodings.  The tables (.DCT) come from
 * tools/mkconv.py and are the same on every platform whatever its byte order; see docs/CONV.md.
 *
 *     dime_cv_open(&big5, read_fn, handle, size);             每張表一個 / one per table
 *     dime_conv_init(&cv, DIME_CV_TABLE, &big5, DIME_CV_UTF8, 0, out_fn, user);
 *     dime_conv_script(&cv, &t2s);                            可加 0～2 個 / none, one or two
 *     while (有資料) dime_conv_write(&cv, bytes, n);
 *     dime_conv_end(&cv);                                     最後一定要呼叫 / always finish with this
 * ========================================================================== */
#ifndef DIME_CONV_H
#define DIME_CONV_H

#include "dime_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 從表格讀 n（<= 64）個位元組；成功傳回非 0 / read n (<= 64) bytes of a table, nonzero on success */
typedef int (*dime_cv_read)(void *user, dime_u32 off, void *buf, dime_u16 n);

/* 兩層查詢表在檔案裡的位置：索引以 key >> 6 找到頁，每頁 64 項、每項 width 位元組。
   Where a two-level lookup table lies in the file: key >> 6 picks a page through the index, and a
   page holds 64 entries of width bytes. */
typedef struct dime_cv_trie { dime_u32 idx, pages; dime_u16 nidx, npages; dime_u8 width; } dime_cv_trie;

/* 一張開啟的表。由 dime_cv_open 填好，使用期間要保留；不必關閉。
   An open table, filled by dime_cv_open.  Keep it while it is in use; nothing needs closing. */
typedef struct dime_cv_table {
    dime_cv_read read;              /* 讀表格的函式 / reads the table */
    void        *user;              /* 傳給 read / passed to read */
    dime_u32     size;              /* 檔案大小 / file size */
    dime_u8      kind;              /* DIME_CVK_* */
    dime_u16     cpnum;             /* 字碼頁編號 / code page number */
    dime_cv_trie a, b;              /* 字碼表：解碼、編碼；字形表：a = 字 -> 紀錄 / decode, encode; or characters */
    dime_u32     rec, phr;          /* 紀錄、詞 / records, phrases */
    dime_u16     nrec;
} dime_cv_table;

#define DIME_CVK_CHARSET 1          /* 字元編碼 / a character encoding */
#define DIME_CVK_SCRIPT  2          /* 字形轉換 / a script conversion */

/* 開啟並檢查表格；傳回 0，或 DIME_CV_E_* / returns 0 or an error */
#define DIME_CV_E_READ   (-1)
#define DIME_CV_E_FORMAT (-2)
int dime_cv_open(dime_cv_table *t, dime_cv_read read, void *user, dime_u32 size);

/* 編碼 / encodings */
#define DIME_CV_TABLE    0          /* 由字碼表決定（Big5、GBK……）/ given by a table */
#define DIME_CV_UTF8     1
#define DIME_CV_UTF16LE  2
#define DIME_CV_UTF16BE  3

#define DIME_CV_SEG      96         /* 一次考慮的字數 / characters looked at together */
#define DIME_CV_MAXWORD  8          /* 詞最長幾個字 / characters in the longest phrase */

/* 一道字形轉換：累積還沒決定的字，湊滿或遇到不相關的字時一起切詞。
   One script conversion: it collects undecided characters, and cuts them into words when full or
   when an unrelated character arrives. */
typedef struct dime_cv_stage {
    const dime_cv_table *t;
    dime_u16    n;                          /* ch 裡的字數 / characters in ch */
    dime_char32 ch[DIME_CV_SEG];            /* 還沒決定的字 / characters not decided yet */
    dime_u16    rec[DIME_CV_SEG];           /* 各字的紀錄編號，從 1 起 / record number, from 1 */
    dime_u32    cost[DIME_CV_SEG + 1];      /* 切到這裡的最小代價 / cheapest cost to get here */
    dime_u32    phr[DIME_CV_SEG + 1];       /* 走到這裡的詞，0 = 單字 / the phrase ending here, 0 = one character */
    dime_u8     len[DIME_CV_SEG + 1];       /* 結束在這裡的詞長 / length of the word ending here */
} dime_cv_stage;

/* 收轉換好的位元組；n 很小（一個字），前端自己緩衝。
   Receives converted bytes, one character at a time; the frontend does the buffering. */
typedef void (*dime_cv_out)(void *user, const dime_u8 *p, dime_u16 n);

#define DIME_CV_NCR      1          /* 目標編碼沒有的字寫成 &#x4E2D; / write missing characters as &#x4E2D; */
#define DIME_CV_BOM      2          /* 開頭加 BOM（UTF-8、UTF-16）/ start with a byte order mark */

/* 一次轉換的全部狀態，由呼叫端配置（內含兩道字形轉換，約 3 KB）；flags 可在 init 之後設。
   All state of one conversion, allocated by the caller (about 3 KB, for two script stages).
   Set flags after dime_conv_init. */
typedef struct dime_conv {
    dime_u8     from, to, nst, flags, started, npend;
    dime_u8     pend[4];                    /* 還沒湊滿一個字的位元組 / bytes of an unfinished character */
    const dime_cv_table *tf, *tt;
    dime_cv_out out;
    void       *user;
    dime_u32    chars;                      /* 讀進的字數 / characters read */
    dime_u32    bad;                        /* 解不開的位元組組合 / sequences that could not be decoded */
    dime_u32    lost;                       /* 目標編碼沒有的字 / characters the target cannot encode */
    dime_cv_stage st[2];
} dime_conv;

/* from/to 是 DIME_CV_TABLE 時要給對應的字碼表；傳回 0，參數不對傳回 -1
   returns 0, or -1 when a needed table is missing or of the wrong kind */
int  dime_conv_init(dime_conv *c, dime_u8 from, const dime_cv_table *tf, dime_u8 to, const dime_cv_table *tt,
                    dime_cv_out out, void *user);
/* 加一道字形轉換（最多兩道，依加入的順序執行，例如簡體 -> 繁體 -> 日文新字體）；滿了或表格不對傳回 -1。
   Add a script conversion.  Up to two run in the order added; returns -1 when full or when the
   table is of the wrong kind. */
int  dime_conv_script(dime_conv *c, const dime_cv_table *t);
/* 送入來源位元組；可以在任何位置切開，字被切斷也沒關係。
   Feed source bytes.  They may be split anywhere, even inside a character. */
void dime_conv_write(dime_conv *c, const dime_u8 *p, dime_u16 n);
/* 結束：處理不完整的尾巴，送出還在考慮的字。/ Finish: settle a cut-off tail and flush undecided characters. */
void dime_conv_end(dime_conv *c);

/* 單字查詢，沒有就傳回 0 / single lookups, 0 when there is none */
dime_char32 dime_cv_decode(const dime_cv_table *t, dime_u16 code);
dime_u16    dime_cv_encode(const dime_cv_table *t, dime_char32 c);

#ifdef __cplusplus
}
#endif
#endif
