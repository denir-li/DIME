#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 傳一個檔，60 秒沒進展就停；印出結果和 ACK 數 / upload one file, stop after 60 s without progress
src=$1; f=$2
a0=$(grep -c "<< ack" /tmp/ncpd.log)
(cd "$src" && printf 'put %s\nbye\n' "$f" | plpftp > /tmp/plpput.out 2>&1) &
pid=$!; last=-1; idle=0; t=0
while kill -0 $pid 2>/dev/null; do
  sleep 5; t=$((t+5))
  acks=$(grep -c "<< ack" /tmp/ncpd.log)
  if [ "$acks" = "$last" ]; then idle=$((idle+5)); else idle=0; last=$acks; fi
  [ $idle -eq 20 ] && touch /tmp/wind_dump   # 卡住 20 秒時倒出 UART 紀錄 / dump the UART trace
  if [ $idle -ge ${STALL:-60} ]; then pkill -P $pid; pkill -x plpftp; echo "$f: STALLED after $t s"; break; fi
done
wait $pid 2>/dev/null
echo "$f: $(grep -E 'Transfer complete|Error' /tmp/plpput.out) acks=$(( $(grep -c '<< ack' /tmp/ncpd.log) - a0 ))"
