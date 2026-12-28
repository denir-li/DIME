#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 等 ncpd 連上 5mx（最多 N 秒）/ wait until ncpd has a link to the emulated Psion
n=${1:-300}
while [ $n -gt 0 ]; do
  plpftp devs 2>/dev/null | grep -q "^C " && exit 0
  sleep 5; n=$((n-5))
done
exit 1
