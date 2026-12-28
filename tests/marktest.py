#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 輸入法列右端標記（/M 【祐】、/M2 [祐]）：能顯示「祐」就用祐，不能（例如 GB2312）就用「示右」；
# 選字清單不會用到保留給標記的格子；沒開 /M 時第 26 列和以前一樣。
# The mark at the right end (/M, /M2): 祐 where it can be shown, 示右 otherwise, as in GB2312.  Candidates never use the
# cells reserved for it, and without /M row 26 is unchanged.
import subprocess, sys
host, phrase, cp950, cp936 = sys.argv[1:5]
KEYS = "K 1675 0\nK 3920 0\nK 3920 0\nB\n"   # ㄧ、一聲、空白開選字表（候選很多）/ type yi and open its long candidate list
def run(*args):
    out = subprocess.run([host, *args, phrase], input=KEYS, capture_output=True, text=True).stdout
    bar = [l for l in out.splitlines() if l.startswith("BAR")]
    mark = [l for l in out.splitlines() if l.startswith("MARK")]
    return bar[0] if bar else "", mark[0].split() if mark else None
# 文字佔幾格（略過前面的標籤） / cells used, skipping the prefix
def cells(s): return sum(1 if ord(c) < 0x80 else 2 for c in s[4:])
fail = 0
# 印出一項結果並累計失敗數 / print one result and count failures
def check(name, ok, info):
    global fail
    print("ok  " if ok else "FAIL", name, info); fail += not ok
b0, m0 = run("--cp", cp950)
check("off: no mark", m0 is None, b0)
b1, m1 = run("--cp", cp950, "--mark")
check("cp950: 【祐】", m1 and m1[1] == "【祐】", m1)
check("cp950: list leaves 7 cells (6 + gap)", m1 and int(m1[3]) <= 80 - 7, m1)
check("cp950: same list as without mark when it fits", b0 == b1, b1)
b2, m2 = run("--cp", cp936, "--mark")
check("cp936: 【示右】", m2 and m2[1] == "【示右】", m2)
check("cp936: list leaves 9 cells", m2 and int(m2[3]) <= 80 - 9, m2)
b3, m3 = run("--mark")
check("no codepage: 【祐】", m3 and m3[1] == "【祐】", m3)
b4, m4 = run("--cp", cp950, "--mark2")
check("/M2: [祐]", m4 and m4[1] == "[祐]", m4)
check("/M2: list leaves 5 cells (4 + gap)", m4 and int(m4[3]) <= 80 - 5, m4)
b5, m5 = run("--cp", cp936, "--mark2")
check("/M2 cp936: [示右]", m5 and m5[1] == "[示右]", m5)
print("%d failed" % fail)
sys.exit(1 if fail else 0)
