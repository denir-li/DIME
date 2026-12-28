# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 用 prc-tools-remix（m68k-palmos-gcc、multigen、build-prc）與 PilRC 建置 dime.prc
# Build dime.prc with prc-tools-remix and PilRC:
#   make            （PATH 裡要有 m68k-palmos-gcc、pilrc；SDK 用 palmdev-prep 設好的 5r3）
#
# 程式碼超過 m68k 單一 code 資源的 32 KB，所以拆兩段：前端在主程式段（code #1），核心在
# "dimecore"（code #2），漢字轉碼 dime_conv.c 放 "dimeconv"（code #3）。核心物件檔用 objcopy 把 .text 改名，原始碼不用改；前端用
# -include palmsect.h 看到帶 section 屬性的核心宣告。見 palmsect.h 的說明。
CORE   = ../../core
FESRC  = DimePad.c pmcore.c ../epoc/epglue.c ../uefi/efikey.c ../dos/doskey.c
CORESRC = $(wildcard $(CORE)/src/*.c) coremem.c
CC     = m68k-palmos-gcc
OBJCOPY = m68k-palmos-objcopy
MULTIGEN = multigen
INC    = -I$(CORE)/include -I$(CORE)/src -I../dos -I../uefi -I../epoc -I.
# 擴充字庫（tools/extphrase.py）最多一個音 181 字，核心預設的 72 個候選字放不下
# the extended table has up to 181 characters per syllable; the core's default is 72 candidates
CFLAGS = $(EXTRA) -DDIME_MAX_CAND=200 -Os -Wall -Wno-multichar -palmos5r3 $(INC)
B      = obj

FEOBJ   = $(patsubst %.c,$(B)/fe_%.o,$(notdir $(FESRC)))
COREOBJ = $(patsubst %.c,$(B)/core_%.o,$(notdir $(CORESRC)))
vpath %.c . ../epoc ../uefi ../dos $(CORE)/src

dime.prc: dime dime.def DimePad.rcp DimePadRsc.h icon.bmp smallicon.bmp
	pilrc -q DimePad.rcp
	build-prc dime.def dime *.bin

dime: $(FEOBJ) $(COREOBJ) $(B)/dime-sections.o dime-sections.ld
	$(CC) $(CFLAGS) -o $@ $(FEOBJ) $(COREOBJ) $(B)/dime-sections.o dime-sections.ld
	m68k-palmos-size $@

$(B)/fe_%.o: %.c palmsect.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -include palmsect.h -c $< -o $@

# 標頭改了就全部重編，否則新舊結構會混在一起 / rebuild everything when a header changes
$(FEOBJ) $(COREOBJ): $(wildcard $(CORE)/include/*.h $(CORE)/src/*.h ../dos/*.h ../uefi/*.h ../epoc/*.h) $(filter-out palmsect.h,$(wildcard *.h)) Makefile

# 核心：改名 .text → dimecore，memcpy → dime_core_memcpy / move the core into "dimecore"
$(B)/core_%.o: %.c
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -c $< -o $@.tmp
	$(OBJCOPY) --rename-section .text=$(if $(filter dime_conv,$*),dimeconv,dimecore) --redefine-sym memcpy=dime_core_memcpy $@.tmp $@
	@rm -f $@.tmp

dime-sections.s dime-sections.ld: dime.def
	$(MULTIGEN) dime.def
$(B)/dime-sections.o: dime-sections.s
	@mkdir -p $(B)
	$(CC) -c $< -o $@

palmsect.h: $(CORE)/include/dime.h $(CORE)/include/dime_conv.h ../../tools/palmsect.py
	python3 ../../tools/palmsect.py $(CORE)/include/dime.h $(CORE)/include/dime_conv.h > $@

clean:
	rm -rf $(B) dime dime.prc *.bin dime-sections.s dime-sections.ld
.PHONY: clean
