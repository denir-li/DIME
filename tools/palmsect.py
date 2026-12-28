#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
"""palmsect.py - 產生 frontends/palmos/palmsect.h：核心 API 加上 section("dimecore") 的宣告.

用法 / usage:  python3 tools/palmsect.py core/include/dime.h core/include/dime_conv.h > frontends/palmos/palmsect.h
所有 dime.h 裡的公開函式都會重新宣告一次（前端沒用到的也無妨）。
"""
import re, sys

# 從標頭檔取出函式宣告，加上區段屬性 / take function declarations from a header and add the section attribute
def decls_of(path, macro):
    src = open(path, encoding='utf-8').read()
    src = re.sub(r'/\*.*?\*/', '', src, flags=re.S)
    src = re.sub(r'//[^\n]*', '', src)
    src = '\n'.join(l for l in src.splitlines() if not l.lstrip().startswith('#'))
    out = []
    for m in re.finditer(r'([A-Za-z_][^;{}]*?\b(dime_[a-z0-9_]+)\s*\([^;{}()]*\))\s*;', src):
        d = ' '.join(m.group(1).split())
        d = re.sub(r'^extern "C" \{ ?', '', d)
        if d.startswith('typedef') or '(*' in d:
            continue
        out.append(f'{d} {macro};')
    return out


decls = decls_of(sys.argv[1], 'DIME_PALM_SECT') + decls_of(sys.argv[2], 'DIME_PALM_CONV')
print('/* SPDX-License-' 'Identifier: Apache-2.0 OR BSD-2-Clause-Patent */')
print('''/* palmsect.h - 由 tools/palmsect.py 從 dime.h 產生，請勿手改 / generated, do not edit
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
#define DIME_PALM_SECT __attribute__ ((section ("dimecore")))''')
print('\n'.join(decls))
print('#endif')
