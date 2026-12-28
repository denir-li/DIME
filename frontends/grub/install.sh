#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# install.sh <目錄> [--test]
#   在 <目錄>/dime 準備 GRUB 的外部模組（GRUB 的 contrib 機制），不會改到 GRUB 的原始碼。
#   之後在 GRUB 原始碼目錄執行：GRUB_CONTRIB=<目錄> ./bootstrap（或 ./autogen.sh）
#   --test：加上測試紀錄（dime log），給 tests/grubtest.py 用。
# Prepares an out-of-tree GRUB module in <dir>/dime (GRUB's contrib mechanism).
set -e
[ -n "$1" ] || { echo "usage: $0 <dir> [--test]"; exit 1; }
mkdir -p "$1/dime"
OUT=$(cd "$1" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
CORE=$HERE/../../core
cp "$CORE"/include/*.h "$CORE"/src/*.h "$CORE"/src/*.c \
   "$HERE/../dos/doskey.c" "$HERE/../dos/doskey.h" "$HERE/../uefi/efikey.c" "$HERE/../uefi/efikey.h" \
   "$HERE/grubkey.c" "$HERE/grubkey.h" "$HERE/dimegrub.c" "$HERE/Makefile.core.def" "$OUT/dime/"
[ "$2" = "--test" ] && sed -i "s|contrib/dime'|contrib/dime -DDIME_GRUB_TEST'|" "$OUT/dime/Makefile.core.def"
echo "DIME prepared in $OUT/dime; now run in the GRUB tree: GRUB_CONTRIB=$OUT ./bootstrap"
