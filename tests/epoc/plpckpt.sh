#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 一個一個檔案傳進模擬的 Psion，每傳完一個就存模擬機狀態；失敗就從上一個狀態重開 MAME、重接 Remote link 再傳
# Upload files one by one, saving a machine state after each; on failure restart MAME from the last state,
# toggle Remote link and retry.     ./plpckpt.sh SRCDIR FILE...     （第一個狀態是 boot / first state is "boot"）
src=$1; shift
st=${START:-boot}; n=${START_N:-0}
for f in "$@"; do
  ok=0
  for try in 1 2 3 4 5 6 7 8; do
    if ./plpwait.sh 150; then
      # plpftp 在背景跑；ncpd 記錄 60 秒沒有新的 ACK 就當作卡住，砍掉重來
      # run plpftp in the background; if ncpd logs no new ACK for 60 s, treat it as stuck and kill it
      (cd "$src" && printf '%bput %s\nbye\n' "${DEST:+cd $DEST\n}" "$f" | plpftp > /tmp/plpput.out 2>&1) &
      pid=$!; last=-1; idle=0
      while kill -0 $pid 2>/dev/null; do
        sleep 5
        acks=$(grep -c "<< ack" /tmp/ncpd.log 2>/dev/null)
        if [ "$acks" = "$last" ]; then idle=$((idle+5)); else idle=0; last=$acks; fi
        if [ $idle -ge 60 ]; then pkill -P $pid; pkill -x plpftp; break; fi
      done
      wait $pid 2>/dev/null
      out=$(grep -E "Transfer complete|Error" /tmp/plpput.out)
    else
      out="no link"
    fi
    echo "$f try $try: $out"
    case "$out" in *"Transfer complete"*)
      n=$((n+1)); st=ck$n; echo "save $st" > /tmp/mame_cmd; sleep 8; ok=1; break;; esac
    # 分四層恢復：連線還在就直接重傳；不在就重開 ncpd；再把 Remote link 關掉再開；最後才從狀態重開 MAME
    # tiered recovery: retry if the link is still up; else restart ncpd; else toggle Remote link; else restore the state
    if [ $try -le 2 ] && plpftp devs 2>/dev/null | grep -q "^C "; then
      echo "  -> link still up, retrying"; continue
    fi
    if [ $try -le 3 ]; then
      # 只重開 ncpd：Psion 卡住時還會回應新的連線要求（Series 5 實測）
      # restart only ncpd: a stuck Psion still answers a new link request (seen on the Series 5)
      echo "  -> restarting ncpd"
      pkill -9 -x ncpd; sleep 3
      LD_PRELOAD=./ptylines.so stdbuf -oL -eL ncpd -d -s /tmp/psion -b ${NCPDBAUD:-115200} ${NCPDV:--v ll -v pd} > /tmp/ncpd.log 2>&1 &
      sleep 10; ./plpwait.sh 60 && continue
    fi
    if [ $try -le 5 ]; then
      echo "  -> toggling Remote link"
      cp relink.txt /tmp/mame_cmd; sleep 30
      ./plpwait.sh 60 && continue
    fi
    echo "  -> restart from state $st"
    ./plpdown.sh; sleep 1
    { echo "wait 60"; echo "load $st"; echo "wait 300"; cat relink.txt; echo "wait 6000000"; echo quit; } > resume.txt
    SCRIPT=resume.txt BAUD=${BAUD:-57600} NCPDBAUD=${NCPDBAUD:-115200} BOOTWAIT=40 ./plpup.sh
  done
  # 一個檔一直傳不進去就停：分段檔少一段，接起來就是錯的 / stop if a file never makes it (a missing part breaks the join)
  if [ $ok = 0 ]; then echo "giving up on $f; last state: $st"; exit 1; fi
done
echo "last state: $st"
