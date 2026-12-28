#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 用 ER5 C++ SDK（https://github.com/static-void/psion_cpp_sdk_linux）建置 DIME.FEP
# Build DIME.FEP with the ER5 C++ SDK for Linux.
#   . /path/to/start_epoc_sdk.sh && frontends/epoc/build.sh
# ER5 的 makmake 要求專案放在 $EPOCROOT 底下：這裡建一個 $EPOCROOT/dime，裡面用符號連結
# 指回這個 repo（DEF 檔在 frontends/epoc/bmarm/）。
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd -P)
repo=$(CDPATH='' cd -- "$here/../.." && pwd -P)
: "${EPOCROOT:?source start_epoc_sdk.sh first}"
prj=$EPOCROOT/dime
mkdir -p "$prj"
ln -sfn "$repo/core" "$prj/core"
ln -sfn "$repo/frontends" "$prj/frontends"
ln -sfn "$here/bmarm" "$prj/bmarm"
cd "$here"
# 擴充字庫（tools/extphrase.py）最多一個音 181 字，核心預設的候選字上限（72）放不下；
# ER5 的 mmp 沒有 MACRO，所以直接加在編譯參數
# The extended table has up to 181 characters per syllable, more than the core's default of 72
# candidates.  ER5 project files have no MACRO statement, so the define goes in the makefile.
for p in dimefep dimeset dimepop dimejoin dimeconv; do
    makmake $p marm
    sed -i 's/-D__EPOC32__/-D__EPOC32__ -DDIME_MAX_CAND=200/' $p.marm
    make -f $p.marm rel
done

echo "built: $EPOCROOT/epoc32/release/marm/rel/dime.fep, dimeset.exe"
