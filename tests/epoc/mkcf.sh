#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 做一張 CF 卡映像（MBR + 一個 FAT16 分割區，同真的 CF 卡；MAME 的 ataflash 用 CHD），把檔案放進去
# build a CF card CHD (MBR + one FAT16 partition, like a real card) holding a directory tree
#   mkcf.sh OUT.chd DIR      （DIR 底下的目錄結構照抄到卡上，例如 DIR/System/Fep/DIME.FEP）
set -eu
out=$(realpath -m "$1"); dir=$2; img=${out%.chd}.img
rm -f "$img" "$out"
dd if=/dev/zero of="$img" bs=1M count=16 2>/dev/null
printf 'start=63, type=6, bootable\n' | sfdisk -q "$img"
mkfs.fat -F 16 -n DIME --offset 63 "$img" $(( (16 * 2048 - 63) / 2 )) >/dev/null
export MTOOLS_SKIP_CHECK=1
p="$img@@32256"                                  # 分割區從第 63 磁區開始 / partition at sector 63
cd "$dir"
find . -type d ! -name . | sed 's|^\./||' | while read -r d; do mmd -i "$p" "::$d"; done
find . -type f | sed 's|^\./||' | while read -r f; do mcopy -i "$p" "$f" "::$f"; done
cd - >/dev/null
chdman createhd -i "$img" -o "$out" -c none >/dev/null 2>&1
# 完整的 CF 卡 CIS（記憶體對映與 I/O 兩種設定），MAME 從 CHD 的 'CIS ' 中繼資料讀取；
# 內建的 CIS 沒有 CFTABLE_ENTRY，EPOC 會拒絕這張卡 
# A complete CIS with memory-mapped and I/O configurations, read by MAME from the CHD's 'CIS ' metadata.  MAME's
# default one has no CFTABLE_ENTRY and EPOC rejects such a card.
chdman addmeta -i "$out" -t "CIS " -vf "$(dirname "$0")/cf-cis.bin" >/dev/null 2>&1
echo "$out: 16 MB, MBR + FAT16"
