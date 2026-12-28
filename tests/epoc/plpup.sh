#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 啟動 plpbridge + MAME（5mx, Cable）+ ncpd / bring up the serial link to the emulated Psion
cd "${EMU:-.}"   # 放 roms/、plpbridge、ptylines.so 的目錄 / dir with roms/, plpbridge, ptylines.so
rm -f error.log; rm -rf snap
./plpbridge /tmp/psion 5555 ${BAUD:-57600} /tmp/psion.lines 2> /tmp/bridge.log &
sleep 1
WIND_SERIAL_LINES=/tmp/psion.lines WIND_SERIAL_CPS=${CPS:-80000} DIME_MAME_SCRIPT=${SCRIPT:-cable57600.txt} SDL_VIDEODRIVER=dummy timeout 7200 ${MAME:-mame} ${MACHINE:-psion5mx} -bios ${BIOS:-255} -rompath roms -bitb socket.127.0.0.1:5555 -video none -sound none -skip_gameinfo -log -autoboot_script ${DIME:-.}/tests/epoc/mamerun.lua -snapshot_directory snap > /tmp/mame-rl.log 2>&1 &
sleep ${BOOTWAIT:-60}
LD_PRELOAD=./ptylines.so stdbuf -oL -eL ncpd -d -s /tmp/psion -b ${NCPDBAUD:-115200} ${NCPDV:--v ll -v pd} > /tmp/ncpd.log 2>&1 &
