#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 把檔案傳進模擬的 Psion，失敗就把 Remote link 關掉再開（經 mamerun.lua 的指令檔）後重試
# Upload files to the emulated Psion; on failure toggle Remote link off/on (via mamerun.lua's command file) and retry
#   ./plpput.sh DIR FILE...      （傳到 C:\ / to C:\）
cd "$1"; shift
for f in "$@"; do
  for try in 1 2 3 4; do
    "${EMU:-.}"/plpwait.sh 180 || true
    out=$(printf 'put %s\nbye\n' "$f" | timeout 3000 plpftp 2>&1 | grep -E "Transfer complete|Error")
    echo "$f try $try: $out"
    case "$out" in *"Transfer complete"*) break;; esac
    cp "${EMU:-.}"/relink.txt /tmp/mame_cmd; sleep 40
  done
done
