#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 關掉橋接、MAME、ncpd / stop the bridge, MAME and ncpd
pkill -9 -x ncpd; pkill -9 -x plpbridge; pkill -9 -x socat
ps -eo pid,args | grep -E "${MAME:-mame} (psion5mx|revo)" | grep -v grep | awk '{print $1}' | xargs -r kill -9
