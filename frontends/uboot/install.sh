#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# install.sh <U-Boot 原始碼目錄> [--test]
#   把 DIME 與 U-Boot 前端複製到 <U-Boot>/lib/dime/，加上 Kconfig 選項 CMD_DIME。
#   之後在 menuconfig 開啟 "DIME input method"，或 scripts/config --enable CMD_DIME。
#   --test：加上測試紀錄（dime log 指令），給 tests/ubootest.py 用。
# Copies DIME and this frontend into <U-Boot>/lib/dime and adds CMD_DIME.
set -e
UB=$1
[ -f "$UB/Kconfig" ] || { echo "usage: $0 <u-boot tree> [--test]"; exit 1; }
HERE=$(cd "$(dirname "$0")" && pwd)
CORE=$HERE/../../core
mkdir -p "$UB/lib/dime"
cp "$CORE"/include/*.h "$CORE"/src/*.h "$CORE"/src/*.c "$UB/lib/dime/"
cp "$HERE/../dos/doskey.c" "$HERE/../dos/doskey.h" "$HERE/../uefi/efikey.c" "$HERE/../uefi/efikey.h" \
   "$HERE/termkey.c" "$HERE/termkey.h" "$HERE/cmd_dime.c" "$UB/lib/dime/"
{
    echo "# DIME（由 frontends/uboot/install.sh 產生）"
    echo "obj-y += dime.o dime_phrase.o dime_table.o dime_util.o doskey.o efikey.o termkey.o cmd_dime.o"
    echo "ccflags-y += -I\$(src)"
    [ "$2" = "--test" ] && echo "ccflags-y += -DDIME_UBOOT_TEST"
    true
} > "$UB/lib/dime/Makefile"
cat > "$UB/lib/dime/Kconfig" <<'K'
config CMD_DIME
	bool "DIME input method (dime command, dime stdio device)"
	depends on CMDLINE
	imply USB_KEYBOARD_FN_KEYS
	help
	  Bopomofo, .cin table, kana-kanji and Hangul input on the U-Boot
	  console (https://github.com/denir-li/dime).
K
grep -q 'lib/dime/Kconfig' "$UB/lib/Kconfig" || echo 'source "lib/dime/Kconfig"' >> "$UB/lib/Kconfig"
grep -q 'CMD_DIME' "$UB/lib/Makefile" || echo 'obj-$(CONFIG_$(PHASE_)CMD_DIME) += dime/' >> "$UB/lib/Makefile"
echo "DIME installed into $UB/lib/dime"
