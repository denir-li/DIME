/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * hkglue.h - Haiku 前端的純 C 部分：按鍵轉換與 inline 組字事件
 *            portable part of the Haiku frontend: key translation and the
 *            input method event stream (B_INPUT_METHOD_STARTED/CHANGED/STOPPED)
 * DimeMethod.cpp 把事件轉成 BMessage；host 測試（tests/hktest.c）直接檢查事件。
 * ========================================================================== */
#ifndef HKGLUE_H
#define HKGLUE_H
#include "dime.h"
#include "doskey.h"

#define HK_STARTED 0            /* 與 Haiku 的 B_INPUT_METHOD_* 相同 / same as Haiku */
#define HK_STOPPED 1
#define HK_CHANGED 2
#define HK_MAXCLAUSE (DIME_MAX_SEG)

typedef struct hk_event {
    int op;                     /* HK_* */
    const char *str;            /* CHANGED：UTF-8 字串 / be:string */
    int len;                    /* 位元組數 / bytes */
    int confirmed;              /* be:confirmed：1 = 送出 / commit */
    int nclause;
    int cstart[HK_MAXCLAUSE], cend[HK_MAXCLAUSE];   /* be:clause_start/end（位元組）*/
    int sel0, sel1;             /* be:selection（位元組）*/
} hk_event;

typedef void (*hk_emit_fn)(void *user, const hk_event *ev);
#define DIME_PRE_MAX_HK 64

typedef struct hk_ime {
    dos_ime dos;                /* 按鍵對應沿用 doskey.c / key mapping from doskey.c */
    dime_ctx *ctx;
    int active;                 /* 已送出 STARTED / composition in progress */
    hk_emit_fn emit;
    void *user;
    char buf[4 * (DIME_PRE_MAX_HK + DIME_COMMIT_MAX) + 8];
} hk_ime;

/* Haiku 修飾鍵 / modifiers (InterfaceDefs.h) */
#define HK_SHIFT   0x01
#define HK_COMMAND 0x02         /* 預設是 Alt 鍵 / the Alt key by default */
#define HK_CONTROL 0x04
#define HK_OPTION  0x40

void hk_init(hk_ime *h, dime_ctx *ctx, hk_emit_fn emit, void *user);
/* 一個 B_KEY_DOWN：byte = 第一個位元組，raw_char、key、modifiers 同訊息欄位。
   回傳 1 = 輸入法用掉了；0 = 原訊息要在送出的事件之後繼續傳下去。
   One B_KEY_DOWN: byte is its first byte, the others are the message fields of those names.  Returns 1 if used, 0
   if the message must go on after the events emitted. */
int  hk_key(hk_ime *h, int byte, int raw_char, int key, unsigned modifiers);
/* 失去焦點、切換輸入法：送出組字中的內容 / deactivate: commit everything */
void hk_deactivate(hk_ime *h);
/* 候選字視窗的內容：第 k 列（本頁）的標號與文字（UTF-8），沒有回傳 0
   Candidate window: label and UTF-8 text of row k on this page, 0 if there is none */
int  hk_candidate_row(hk_ime *h, int k, char *label, char *text, int textmax);
int  hk_utf8(dime_char32 c, char *o);
/* 圖示用的一個字：英數是「英」，否則取自輸入法名稱（注、倉、한…）
   one character for the icon: U+82F1 in English mode, else from the engine's name */
dime_char32 hk_state_char(hk_ime *h);

#endif
