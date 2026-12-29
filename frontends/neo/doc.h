/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * doc.h - 文件：存在系統檔案裡的 UTF-8 文字 / documents: UTF-8 text in system files
 *
 * 檔案就是文件本身，每次編輯都直接寫進去，沒有另外的副本，所以不需要「存檔」，隨時關機也不會
 * 掉字。八個檔案對應 File 1 到 File 8 鍵。
 * The file is the document: every edit goes straight into it and there is no other copy, so
 * there is nothing to save and switching off at any time loses nothing.  Eight files go with the
 * keys File 1 to File 8.
 * ========================================================================== */
#ifndef DOC_H
#define DOC_H

#include "os3k.h"

#define DOC_SLOTS 8

typedef struct doc {
    uint16_t id;                /* 系統的檔案編號，0 = 沒有開啟 / system file ID, 0 = none open */
    const uint8_t *text;        /* 每次編輯後會變 / changes after every edit */
    uint32_t len;
} doc;

/* 開啟第 slot 個檔案（0 起算），沒有就建立 / open file `slot` (from 0), creating it if needed */
bool doc_open(doc *d, int slot);
/* 在 at 插入、從 at 刪除 n 個位元組；沒成功就回傳 false，內容不變
 * Insert n bytes at `at`, or delete n from there; false, with nothing changed, on failure. */
bool doc_insert(doc *d, uint32_t at, const uint8_t *s, uint32_t n);
bool doc_delete(doc *d, uint32_t at, uint32_t n);

/* UTF-8。next：解碼 at 的字並移到下一個；prev：前一個字的開頭。錯誤的位元組當成一個 U+FFFD。
 * UTF-8.  next decodes the character at *at and moves past it; prev gives the start of the one
 * before.  Each invalid byte counts as one U+FFFD. */
uint32_t doc_next(const doc *d, uint32_t *at);
uint32_t doc_prev(const doc *d, uint32_t at);
int      utf8_put(uint8_t *p, uint32_t c);

#endif /* DOC_H */
