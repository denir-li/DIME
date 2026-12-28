#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 下載字表與字型的原始資料（固定版本），放到 build/ext/；本專案不收錄這些檔案
# Download the pinned sources of the tables and fonts into build/ext/; they are not part of this repository.
#   tools/fetch-sources.sh [--mozc] [--fonts] [目錄 / directory]
#   --mozc    Mozc 辭書（約 95 MB）/ the Mozc dictionary (about 95 MB)
#   --fonts   點陣字型：夜照飛、DotGothic16、DOSGothic / bitmap fonts
# 需要 / needs: git, python3, make
set -eu
mozc=; fonts=; out=
for a; do case $a in
  --mozc) mozc=1;; --fonts) fonts=1;;
  -*) echo "usage: $0 [--mozc] [--fonts] [directory]" >&2; exit 2;;
  *) out=$a;; esac; done
root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd -P)
out=${out:-$root/build/ext}
mkdir -p "$out"

# get 名稱 網址 commit 路徑... / name URL commit paths...
get() {
    n=$1 url=$2 rev=$3; shift 3
    d=$out/$n
    if [ "$(git -C "$d" rev-parse HEAD 2>/dev/null || true)" = "$rev" ] && [ -z "$(git -C "$d" ls-files -d | head -1)" ]; then
        echo "$n: ok"; return
    fi
    rm -rf "$d"
    git init -q "$d"
    git -C "$d" remote add origin "$url"
    git -C "$d" config remote.origin.promisor true
    git -C "$d" config remote.origin.partialclonefilter blob:none
    [ $# = 0 ] || git -C "$d" sparse-checkout set --no-cone "$@"
    git -C "$d" fetch -q --depth 1 --filter=blob:none origin "$rev"
    git -C "$d" -c advice.detachedHead=false checkout -q FETCH_HEAD
    echo "$n: $rev"
}

get McBopomofo https://github.com/openvanilla/McBopomofo 34fad8208fade9b6f99fe9961baaeb007c1f1bc4 '/Source/Data/' '/LICENSE.txt'
get cin-tables https://github.com/chinese-opendesktop/cin-tables e547575871bc5994dc558652f30db91f5150a833 \
    '/cangjie.cin' '/simplecj.cin' '/array30.cin' '/wbx.cin' '/README*' '/LICENSE*'
get OpenCC https://github.com/BYVoid/OpenCC 553a89715de7a5dabcd5706b8987179e7fe82eec '/data/dictionary/' '/LICENSE'
get skk-dict https://github.com/skk-dev/dict 0a164e6b990c5eb5b59eb7d8789f08865dc2f644 '/SKK-JISYO.ML'
[ -z "$mozc" ] || get mozc https://github.com/google/mozc 777d74052f210f307ebab08d7ae052cdba36da19 '/src/data/dictionary_oss/' '/LICENSE'
if [ -n "$fonts" ]; then
    get Nightgazer https://github.com/scott0107000/Nightgazer-Bitmap e0055c34106ec52359908c6594568e0b03587cd8 '/Nightgazer16.ttf' '/GPL.txt' '/LICENSE'
    get DotGothic16 https://github.com/fontworks-fonts/DotGothic16 14517183ab2f75e8bccafc5a0bff6685d268c687 '/fonts/ttf/' '/OFL.txt'
    get DOSGothic https://github.com/hurss/fonts 3fc1181c6b4af095206068188c3ea966d6738add '/bdf/DOSGothic-16.bdf' '/LICENSE*' '/README*'
fi
# 小麥注音的詞庫要用它自己的工具產生 / McBopomofo builds data.txt with its own tools
d=$out/McBopomofo/Source/Data
[ -f "$d/data.txt" ] || make -s -C "$d" data.txt >/dev/null
ls -l "$d/data.txt"
