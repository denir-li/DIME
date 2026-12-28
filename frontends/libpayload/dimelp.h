/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * dimelp.h - DIME 的 libpayload 前端 / libpayload (coreboot) frontend
 *
 *     console_init();  usb_initialize();
 *     dimelp_font_cbfs("dime/GLYPH.BIN");      讓 printf 能顯示 UTF-8 漢字（有 framebuffer 時）
 *     dimelp_attach_cbfs("dime/PHRASE.DTB");
 *     dimelp_attach_cbfs("dime/ASSOC.DTB");
 *     dimelp_on();                             之後 getchar() 就會收到中文（UTF-8 位元組）
 *     if (dimelp_readline("Name: ", buf, sizeof buf)) printf("%s\n", buf);
 *     dimelp_off();                            交出控制權（selfboot、開機）前呼叫
 *
 * getchar() 的約定：ASCII 與 KEY_*（0x100 以上）和原本一樣；送出的中文是一串 0x80–0xFF 的
 * UTF-8 位元組，一次一個。libpayload 自己的 readline() 會丟掉這些位元組，請改用 dimelp_readline()。
 * getchar() keeps returning ASCII and KEY_* values; converted text arrives as
 * UTF-8 bytes.  libpayload's own readline() drops them: use dimelp_readline().
 * ========================================================================== */
#ifndef DIMELP_H
#define DIMELP_H
#include <libpayload-config.h>
#include <libpayload.h>

/* 字表與字型直接使用傳入的記憶體，不複製 / tables and font are used in place */
int  dimelp_attach(const void *table, size_t size);     /* 回傳 0 或負的 DIME_E_* / 0 or DIME_E_* */
int  dimelp_attach_cbfs(const char *name);
/* 有 DTRE（dtre_lp_on() 已開）時文字和組字列都交給它，不必載入這個字型
   with DTRE on the screen (dtre_lp_on()) this font is not needed */
int  dimelp_font(const void *glyphs, size_t size);      /* DIMEGLY1／2，Unicode 排序 / sorted by code point */
int  dimelp_font_cbfs(const char *name);

int  dimelp_on(void);                   /* 包住目前的輸入裝置，一開始是英數模式 / starts in English mode */
void dimelp_off(void);                  /* 還原 / restore the original drivers */
void dimelp_bar_hide(void);             /* 自己畫畫面之前先收起組字列 / before drawing on the screen yourself */

void dimelp_layout(int layout);         /* 0 大千、1 倚天 26 鍵、2 許氏 / Bopomofo layout */
void dimelp_mark(int mode);             /* 0 無、1 【祐】、2 [祐] / right-end mark */
void dimelp_serial_size(int rows, int cols);    /* 序列終端機大小，預設 24x80 / serial terminal size */

/* 學習表：存在哪裡由 payload 決定（libpayload 沒有檔案系統）/ learned phrases; storage is up to you */
int    dimelp_usrload(const void *data, size_t size);
size_t dimelp_usrsave(void *buf, size_t max);   /* 回傳需要的大小；buf 太小就不寫 / returns the size needed */

/* 讀一行 UTF-8，可以左右移動、插入、刪除，會折行。buf 原本的內容是預設值。
   Enter 回傳 buf，Esc 回傳 NULL（buf 不變）。
   Read one UTF-8 line with editing; buf holds the default.  NULL on Esc. */
char *dimelp_readline(const char *prompt, char *buf, int len);

#endif
