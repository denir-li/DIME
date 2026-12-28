/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* palmsect.h - 由 tools/palmsect.py 從 dime.h 產生，請勿手改 / generated, do not edit
 *
 * m68k 的相對跳躍只有 ±32 KB，dime.prc 的程式碼超過 32 KB，所以拆成兩個 code 資源：
 * 核心的物件檔在連結前用 objcopy 把 .text 整段改名成 "dimecore"（核心原始碼不用改），
 * 前端呼叫核心時 GCC 必須看到帶 section 屬性的宣告，才會經由跳躍表跨段呼叫；
 * 所以前端的每個 .c 都用 -include palmsect.h 編譯。跨段呼叫需要全域資料區，只能在有
 * 全域變數的啟動（一般啟動、帶新全域變數的子程序）裡呼叫核心；系統模式的常駐小函式
 * 與重設時的安裝都在主程式段，不會碰核心。
 * Relative jumps on the m68k reach only 32 KB either way and dime.prc has more code than that, so there are two
 * code resources.  objcopy renames .text of the core's object files to "dimecore" before linking, without any
 * change to the core's source.  GCC calls across segments through the jump table only when it has seen a
 * declaration with the section attribute, so every frontend .c is built with -include palmsect.h.  Such calls need
 * the global data area: the core may be called only from launches that have globals.  The resident functions of
 * system mode, and its installation after a reset, stay in the main segment and never touch the core. */
#ifndef PALMSECT_H
#define PALMSECT_H
#include "dime.h"
#include "dime_conv.h"
#define DIME_PALM_CONV __attribute__ ((section ("dimeconv")))
#define DIME_PALM_SECT __attribute__ ((section ("dimecore")))
dime_u32 dime_ctx_size(void) DIME_PALM_SECT;
dime_u32 dime_mem_used(const dime_ctx *ctx) DIME_PALM_SECT;
dime_ctx *dime_init(void *mem, dime_u32 size, const dime_env *env) DIME_PALM_SECT;
int dime_attach(dime_ctx *ctx, dime_u16 table) DIME_PALM_SECT;
dime_u8 dime_engine_count(const dime_ctx *ctx) DIME_PALM_SECT;
int dime_engine_info_get(const dime_ctx *ctx, dime_u8 engine, dime_engine_info *out) DIME_PALM_SECT;
dime_u16 dime_set_engine(dime_ctx *ctx, dime_u8 engine) DIME_PALM_SECT;
dime_u8 dime_get_engine(const dime_ctx *ctx) DIME_PALM_SECT;
dime_u16 dime_feed(dime_ctx *ctx, dime_u8 type, dime_char32 c) DIME_PALM_SECT;
dime_u8 dime_set_bpmf_layout(dime_ctx *ctx, dime_u8 layout) DIME_PALM_SECT;
dime_u16 dime_select(dime_ctx *ctx, dime_u16 index) DIME_PALM_SECT;
dime_u16 dime_commit(dime_ctx *ctx) DIME_PALM_SECT;
void dime_reset(dime_ctx *ctx) DIME_PALM_SECT;
dime_u16 dime_take_commit(dime_ctx *ctx, dime_char32 *dst, dime_u16 max) DIME_PALM_SECT;
void dime_get_preedit(const dime_ctx *ctx, dime_preedit *out) DIME_PALM_SECT;
void dime_get_candidates(const dime_ctx *ctx, dime_cands *out) DIME_PALM_SECT;
const dime_char32 *dime_candidate(const dime_ctx *ctx, dime_u16 index, dime_u8 *len) DIME_PALM_SECT;
int dime_set_page_size(dime_ctx *ctx, dime_u8 n) DIME_PALM_SECT;
dime_u8 dime_get_status(const dime_ctx *ctx, const dime_char32 **text, dime_u8 *len) DIME_PALM_SECT;
dime_bool dime_userdict_dirty(const dime_ctx *ctx) DIME_PALM_SECT;
dime_u32 dime_userdict_bytes(const dime_ctx *ctx) DIME_PALM_SECT;
dime_u16 dime_userdict_read(dime_ctx *ctx, dime_u32 off, void *dst, dime_u16 n) DIME_PALM_SECT;
int dime_userdict_write(dime_ctx *ctx, dime_u32 off, const void *src, dime_u16 n) DIME_PALM_SECT;
int dime_userdict_end(dime_ctx *ctx) DIME_PALM_SECT;
int dime_cv_open(dime_cv_table *t, dime_cv_read read, void *user, dime_u32 size) DIME_PALM_CONV;
int dime_conv_init(dime_conv *c, dime_u8 from, const dime_cv_table *tf, dime_u8 to, const dime_cv_table *tt, dime_cv_out out, void *user) DIME_PALM_CONV;
int dime_conv_script(dime_conv *c, const dime_cv_table *t) DIME_PALM_CONV;
void dime_conv_write(dime_conv *c, const dime_u8 *p, dime_u16 n) DIME_PALM_CONV;
void dime_conv_end(dime_conv *c) DIME_PALM_CONV;
dime_char32 dime_cv_decode(const dime_cv_table *t, dime_u16 code) DIME_PALM_CONV;
dime_u16 dime_cv_encode(const dime_cv_table *t, dime_char32 c) DIME_PALM_CONV;
#endif
