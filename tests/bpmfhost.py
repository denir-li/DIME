#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 注音鍵盤排列經 DOS 按鍵層（dos_key，和 DOS/UEFI/EPOC 前端共用）的端到端測試：
# 打字母，檢查第 26 列。 / end-to-end check through dos_key
import subprocess, sys
host, tab = sys.argv[1], sys.argv[2]
cases = [  # layout, keys ('_' = space), 第 26 列應有的字 / expected bar text
    (1, "ge_", "機"), (1, "vuk", "去"), (1, "m_", "安"), (1, "hf", "而"),
    (2, "jj", "至"), (2, "gj", "惡"), (2, "ld", "而"), (2, "cem_", "先"),
    (0, "5j4", "助"),
]
fail = 0
for lay, keys, want in cases:
    inp = ""
    for ch in keys:
        if ch == "_": inp += "K 3920 0\n"
        else: inp += "K 00%02X 0\n" % ord(ch) if not ch.isdigit() else "K 00%02X 0\n" % ord(ch)
    inp += "B\n"
    out = subprocess.run([host, "--bpmf", str(lay), tab], input=inp, capture_output=True, text=True).stdout
    bar = [l for l in out.splitlines() if l.startswith("BAR")]
    ok = bool(bar) and want in bar[0]
    print("ok  " if ok else "FAIL", lay, keys, bar[0] if bar else out)
    fail += not ok
print("%d cases, %d failed" % (len(cases), fail))
sys.exit(1 if fail else 0)
