# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# DIME：host 建置與測試 / host build and tests
CC      ?= cc
CFLAGS  ?= -O2 -g
WARN     = -std=c89 -pedantic -Wall -Wextra -Werror
INC      = -Icore/include -Icore/src -Ifrontends/dos
CORE     = core/src/dime.c core/src/dime_phrase.c core/src/dime_table.c core/src/dime_util.c

all: build/dimehost

build/dimehost: $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/uboot/termkey.c frontends/grub/grubkey.c frontends/libpayload/lpkey.c frontends/host/dimehost.c core/include/*.h core/src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) $(INC) -Ifrontends/uefi -Ifrontends/uboot -Ifrontends/grub -Ifrontends/libpayload -o $@ $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/uboot/termkey.c frontends/grub/grubkey.c frontends/libpayload/lpkey.c frontends/host/dimehost.c

# 原始資料（固定版本，下載到 build/ext/）/ pinned upstream sources, downloaded to build/ext/
sources:
	tools/fetch-sources.sh
sources-all:
	tools/fetch-sources.sh --mozc --fonts
# 字表：配方在 tools/mktables.py；已有的不重做 / tables, see tools/mktables.py; existing files are kept
tables:
	@python3 tools/mktables.py
tables-mozc:
	@python3 tools/mktables.py MOZC MOZCS
# 和記錄的 SHA-256 比對（小端序與大端序）/ compare with the recorded checksums, both byte orders
test-tables:
	python3 tools/mktables.py --check
	python3 tools/mktables.py --check --be

# 和固定的測試資料（tests/golden，錄自 DOSIME 2.3）逐鍵比對 / key-by-key comparison with the golden files
test: build/dimehost build/glytest tables codepages
	python3 tests/big5test.py build/cp/CP950.DTB
	python3 tests/udatest.py build/dimehost build/cp/CP950.DTB $(wildcard $(FONTS)/B5_16.FNT)
	python3 tests/difftest.py
# 同一份資料，在模擬器裡跑真正的 DOSIME.COM；加上載入／存檔／卸載／Windows 模式與標記
# the same data through the real DOSIME.COM in an emulator, plus life cycle and mark tests
build/dos/TK.COM: tests/pcemu/tk.asm
	@mkdir -p build/dos
	nasm -f bin -o $@ $<
test-dos: dos build/dos/TK.COM tables codepages
	python3 tests/difftest.py --dos3
	python3 tests/difftest.py --dos3 --utf8
	python3 tests/dos3life.py
	python3 tests/dosmark.py
	python3 tests/dosedit.py
	python3 tests/doswin.py
.PHONY: sources sources-all tables-mozc test-tables

# 注音鍵盤排列（倚天 26 鍵、許氏、大千經 DIME_EV_BPMFKEY）/ Bopomofo layouts
build/bpmftest: $(CORE) tests/bpmftest.c core/include/*.h core/src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) $(INC) -Icore/src -o $@ $(CORE) tests/bpmftest.c
test-bpmf: build/bpmftest build/dimehost tables
	./build/bpmftest build/tables/PHRASE.DTB
	python3 tests/bpmfhost.py build/dimehost build/tables/PHRASE.DTB
# 輸入法列右端標記（/M）/ right-end mark
test-mark: build/dimehost tables codepages
	python3 tests/marktest.py build/dimehost build/tables/PHRASE.DTB build/cp/CP950.DTB build/cp/CP936.DTB
.PHONY: test-mark
.PHONY: test-bpmf

# 漢字轉碼 / text conversion（docs/CONV.md）
CONV     = core/src/dime_conv.c frontends/conv/dimeconv.c
conv: build/dimeconv
	python3 tools/mkconv.py
build/dimeconv: $(CONV) core/include/dime_conv.h core/include/dime_types.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -Icore/include -o $@ $(CONV)
build/convfuzz: core/src/dime_conv.c tests/convfuzz.c core/include/dime_conv.h
	@mkdir -p build
	$(CC) -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all $(WARN) -Icore/include -o $@ core/src/dime_conv.c tests/convfuzz.c
test-conv: build/dimeconv build/convfuzz
	python3 tools/mkconv.py --check
	python3 tests/convtest.py build/dimeconv build/conv --fuzz build/convfuzz
# DOS 版要用完整的 Open Watcom（含 lib286/dos）/ needs a full Open Watcom with the DOS C library
dosconv: build/dos/DIMECONV.EXE
build/dos/DIMECONV.EXE: $(CONV) core/include/dime_conv.h core/include/dime_types.h
	@mkdir -p build/dos/obj
	@for f in $(CONV); do \
	  wcc -zq -ml -0 -ox -s -wx -we -bt=dos -Icore/include -fo=build/dos/obj/$$(basename $$f .c).obj $$f || exit 1; done
	wlink option quiet, stack=8192 system dos name $@ file build/dos/obj/dime_conv.obj, build/dos/obj/dimeconv.obj
	@ls -l $@
.PHONY: conv test-conv dosconv

# Open Watcom 16-bit 編譯檢查（small model，不連結 C 函式庫）/ 16-bit compile check
watcom:
	@for f in $(CORE) core/src/dime_conv.c frontends/dos/doskey.c; do \
	  wcc -zq -ms -zl -s -os -za -wx -we -Icore/include -Icore/src -Ifrontends/dos -fo=build/$$(basename $$f .c).obj $$f || exit 1; done
	@echo "wcc 16-bit: ok"

clean:
	rm -rf build
.PHONY: all tables test test-dos watcom clean

# ---- DOS 前端：DOSIME 3（OpenWatcom 16-bit + nasm）/ DOS frontend ----
DOSCF = -zq -ms -s -zl -os -3 -zdp -wx -DDIME_COMMIT_MAX=32 -Icore/include -Icore/src -Ifrontends/dos
dos: build/dos/DOSIME.COM
build/dos/DOSIME.COM: $(CORE) frontends/dos/*.c frontends/dos/*.h frontends/dos/start.asm core/include/*.h core/src/*.h
	@mkdir -p build/dos/obj
	@for f in $(CORE) frontends/dos/doskey.c frontends/dos/dosres.c; do \
	  wcc $(DOSCF) -fo=build/dos/obj/$$(basename $$f .c).obj $$f || exit 1; done
	wcc $(DOSCF) -nt=INIT_TEXT -nc=INIT -fo=build/dos/obj/dosinit.obj frontends/dos/dosinit.c
	nasm -f obj -o build/dos/obj/start.obj frontends/dos/start.asm
	@printf '%s\n' 'format raw bin' \
	  'option offset=0x100, map=build/dos/dosime.map, nodefaultlibs, quiet' \
	  'order clname CODE segment BEGTEXT segment _TEXT clname DATA segment CONST segment CONST2 segment _DATA clname BSS segment _BSS segment STACKSEG segment CTXSEG clname INIT segment INIT_TEXT segment INIT_DATA' \
	  'file build/dos/obj/start.obj, build/dos/obj/dime.obj, build/dos/obj/dime_phrase.obj, build/dos/obj/dime_table.obj, build/dos/obj/dime_util.obj, build/dos/obj/doskey.obj, build/dos/obj/dosres.obj, build/dos/obj/dosinit.obj' \
	  'name build/dos/DOSIME.COM' > build/dos/l.lnk
	wlink @build/dos/l.lnk 2>&1 | grep -v "W1014: stack segment not found" || true
	@grep -i "_resend" build/dos/dosime.map || true
	@ls -l build/dos/DOSIME.COM
# 輸出編碼表（前端用）/ encoder tables for the DOS frontend
codepages:
	@mkdir -p build/cp
	python3 tools/dimec.py codepage --charset big5eten  --cpnum 950  -o build/cp/CP950.DTB
	python3 tools/dimec.py codepage --charset gb2312 --cpnum 936  -o build/cp/CP936.DTB
	python3 tools/dimec.py codepage --charset cp932  --cpnum 932  -o build/cp/CP932.DTB
	python3 tools/dimec.py codepage --charset euc_kr --cpnum 949  -o build/cp/CP949.DTB
	python3 tools/dimec.py codepage --charset hannom --cpnum 5773 -o build/cp/CP5773.DTB
.PHONY: dos codepages

# ---- UEFI 前端：UEFIME（clang + lld-link，不需要 EDK2）/ UEFI frontend ----
EFICC  = clang -target x86_64-unknown-windows -std=c11 -ffreestanding -fshort-wchar -mno-red-zone \
         -fno-stack-protector -mno-stack-arg-probe -Os -Wall -Wextra -Werror -Wno-unused-parameter \
         -Icore/include -Icore/src -Ifrontends/dos -Ifrontends/uefi
EFISRC = $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/uefi/uefime.c
uefi: build/uefi/UEFIME.EFI build/uefi/test/UEFIME.EFI build/uefi/test/TK.EFI
build/uefi/UEFIME.EFI: $(EFISRC) frontends/uefi/*.h core/include/*.h core/src/*.h frontends/dos/doskey.h
	@mkdir -p build/uefi/obj
	@for f in $(EFISRC); do $(EFICC) -c -o build/uefi/obj/$$(basename $$f .c).o $$f || exit 1; done
	lld-link -subsystem:efi_boot_service_driver -entry:efi_main -nodefaultlib -out:$@ build/uefi/obj/*.o
build/uefi/test/UEFIME.EFI: $(EFISRC) frontends/uefi/*.h core/include/*.h core/src/*.h frontends/dos/doskey.h
	@mkdir -p build/uefi/tobj build/uefi/test
	@for f in $(EFISRC); do $(EFICC) -DUEFIME_TEST -c -o build/uefi/tobj/$$(basename $$f .c).o $$f || exit 1; done
	lld-link -subsystem:efi_boot_service_driver -entry:efi_main -nodefaultlib -out:$@ build/uefi/tobj/*.o
build/uefi/test/TK.EFI: frontends/uefi/tk.c frontends/uefi/efi.h
	@mkdir -p build/uefi/test
	$(EFICC) -c -o build/uefi/test/tk.o frontends/uefi/tk.c
	lld-link -subsystem:efi_application -entry:efi_main -nodefaultlib -out:$@ build/uefi/test/tk.o
.PHONY: uefi
# 16x16 點陣字型：Big5 夜照飛（GPL-3.0）、日文 DotGothic16（OFL-1.1）、韓文 DOSGothic（MIT）、
# 簡體與缺字 GNU Unifont（OFL-1.1；Debian/Ubuntu：fonts-unifont）。先執行 make sources-all。
# 想用坊宋（CC BY-SA 4.0，要自己下載）的話：make fonts FONSUNG=Fonsung-211030.ttf
# 16x16 fonts; run make sources-all first.  Fonsung is optional and must be downloaded by hand.
FONTS   ?= build/fonts
UNIFONT ?= /usr/share/fonts/opentype/unifont/unifont.otf
FONSUNG ?=
EXT      = build/ext
CJKFONT  = python3 tools/cjkfont.py
FNT      = $(FONTS)/B5_16.FNT $(FONTS)/GB_16.FNT $(FONTS)/JIS_16.FNT $(FONTS)/KS_16.FNT
fonts: $(FNT)
$(FONTS)/B5_16.FNT:
	@mkdir -p $(FONTS)
	$(CJKFONT) --enc big5 --ttf $(EXT)/Nightgazer/Nightgazer16.ttf --fallback $(UNIFONT) -o $@
$(FONTS)/GB_16.FNT:
	@mkdir -p $(FONTS)
	$(CJKFONT) --enc gb2312 --ttf $(or $(FONSUNG),$(UNIFONT)) --fallback $(UNIFONT) -o $@
$(FONTS)/JIS_16.FNT:
	@mkdir -p $(FONTS)
	$(CJKFONT) --enc sjis --jisroman --ttf $(EXT)/DotGothic16/fonts/ttf/DotGothic16-Regular.ttf --sample 0.25,0.325 \
	    --fallback $(UNIFONT) --fallback-range 2500-257F -o $@
$(FONTS)/KS_16.FNT:
	@mkdir -p $(FONTS)
	$(CJKFONT) --enc euckr --bdf $(EXT)/DOSGothic/bdf/DOSGothic-16.bdf --fallback $(UNIFONT) -o $@
.PHONY: fonts
# UEFI 用的 HII 字型與測試 / HII font and tests
uefi-font: $(FNT)
	@mkdir -p build/uefi
	python3 tools/mkhiifont.py $(FNT) -o build/uefi/FONT.HPK
test-uefi: uefi build/dimehost tables
	python3 tests/uefitest.py --session all --seeds 2
.PHONY: uefi-font test-uefi
# U-Boot 前端：sandbox 端對端測試（UBOOT = 已用 install.sh --test 安裝並建好 sandbox 的 U-Boot 目錄）
UBOOT ?= u-boot
test-uboot: build/dimehost tables
	python3 tests/ubootest.py --uboot $(UBOOT) --session all --seeds 2
.PHONY: test-uboot
# GRUB 前端：QEMU 端對端測試（GRUBDIR = 用 install.sh --test 建好的 GRUB 建置目錄，見 frontends/grub/README.md）
GRUBDIR ?= grub-build
test-grub: build/dimehost tables
	python3 tests/grubtest.py --grub $(GRUBDIR) --session all --seeds 2
.PHONY: test-grub

# libpayload（coreboot）前端：COREBOOT = coreboot 原始碼，ROM = 建好、沒有 payload 的 QEMU q35 映像檔
COREBOOT ?= coreboot
ROM      ?= $(COREBOOT)/build/coreboot.rom
build/GLYPH16.BIN: $(FNT)
	python3 tools/mkhiifont.py --epoc $(FNT) -o $@
libpayload:
	$(MAKE) -C frontends/libpayload COREBOOT=$(abspath $(COREBOOT))
test-libpayload: build/dimehost tables build/GLYPH16.BIN
	$(MAKE) -C frontends/libpayload COREBOOT=$(abspath $(COREBOOT)) TEST=1
	python3 tests/lptest.py --coreboot $(COREBOOT) --rom $(ROM) --session all --seeds 2
.PHONY: libpayload test-libpayload

# Haiku 前端：hkglue.c 的 host 測試（DimeMethod.cpp 要在 Haiku 上用 frontends/haiku/Makefile 建置）
build/hktest: $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/haiku/hkglue.c tests/hktest.c
	$(CC) $(CFLAGS) $(WARN) $(INC) -Ifrontends/uefi -Ifrontends/haiku -o $@ $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/haiku/hkglue.c tests/hktest.c
test-haiku: build/hktest build/dimehost tables
	python3 tests/hkcheck.py --seeds 50
.PHONY: test-haiku

# EPOC 前端：epglue.c 的 host 測試（DimeFep.cpp 要用 ER5 SDK 建置，見 frontends/epoc/README.md）
build/eptest: $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/epoc/epglue.c tests/eptest.c
	$(CC) $(CFLAGS) $(WARN) $(INC) -Ifrontends/uefi -Ifrontends/epoc -o $@ $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/epoc/epglue.c tests/eptest.c
test-epoc: build/eptest build/dimehost tables codepages
	build/eptest --utf8char
	build/eptest --symbols build/tables/PHRASE.DTB
	python3 tests/epcheck.py --seeds 30
epoc-font: $(FONTS)/B5_16.FNT
	mkdir -p build/epoc && python3 tools/mkhiifont.py --epoc $(FONTS)/B5_16.FNT -o build/epoc/DIMEGLY.BIN
.PHONY: test-epoc epoc-font

# PalmOS 前端：pmcore.c + epglue.c 的 host 測試，與 m68k（大端序、68000 指令）在 qemu 上的測試
PMSRC = $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/epoc/epglue.c frontends/palmos/pmcore.c tests/pmtest.c
PMINC = $(INC) -Ifrontends/uefi -Ifrontends/epoc -Ifrontends/palmos
build/pmtest: $(PMSRC)
	$(CC) $(CFLAGS) $(WARN) $(PMINC) -o $@ $(PMSRC)
build/m68k/pmtest: $(PMSRC)
	@mkdir -p build/m68k
	m68k-linux-gnu-gcc -O2 -m68000 -std=c89 -pedantic -Wall -Wextra -Werror -static $(PMINC) -o $@ $(PMSRC)
test-palm: build/pmtest build/dimehost tables codepages
	python3 tests/pmcheck.py --seeds 30
	python3 tests/pmcheck.py --seeds 10 --recsize 1024
test-palm-m68k: build/m68k/pmtest build/dimehost tables codepages
	python3 tests/pmcheck.py --seeds 10 --qemu
# 裝到 Palm 的資料庫：大端序字表、編碼表、點陣字 / databases to install on the device
palm-pdb: conv $(FONTS)/B5_16.FNT
	@mkdir -p build/palm/pdb
	python3 tools/mktables.py --be PHRASE ASSOC
	for t in PHRASE ASSOC; do python3 tools/dtb2pdb.py build/tables-be/$$t.DTB -o build/palm/pdb/$$t.PDB || exit 1; done
	python3 tools/dimec.py --be codepage --charset big5eten --cpnum 950 -o build/palm/pdb/CP950.DTB
	python3 tools/dtb2pdb.py build/palm/pdb/CP950.DTB -o build/palm/pdb/CP950.PDB
	for t in S2T T2S T2J J2T BIG5; do python3 tools/dtb2pdb.py build/conv/$$t.DCT -o build/palm/pdb/$$t.PDB || exit 1; done
	python3 tools/mkhiifont.py --epoc --native $(FONTS)/B5_16.FNT -o build/palm/pdb/GLYPH.BIN
	python3 tools/dtb2pdb.py build/palm/pdb/GLYPH.BIN -o build/palm/pdb/GLYPH.PDB --name "DIME GLYPH"
# dime.prc：要有 prc-tools-remix（m68k-palmos-gcc、multigen、build-prc）與 PilRC，見 docs/PALM-BUILD.md
palm:
	$(MAKE) -C frontends/palmos
	@mkdir -p build/palm && cp frontends/palmos/dime.prc build/palm/
.PHONY: test-palm test-palm-m68k palm-pdb palm

# dime.sis 要用 ER5 SDK 的 MAKESIS.EXE（Wine 可以跑）；Linux 版 makesis 做的是 ER6 格式，ER5 認不出來。
# Wine 若一啟動就當掉，用乾淨的環境跑：MAKESIS='env -i PATH=/usr/bin:/bin HOME=... wine .../makesis.exe'
# dime.sis needs the SDK's MAKESIS.EXE (Wine works); the Linux port writes the ER6 format, which ER5 rejects
MAKESIS ?= wine $$EPOCROOT/epoc32/tools/makesis.exe
# EPOC：用 ER5 C++ SDK（psion_cpp_sdk_linux，先 source start_epoc_sdk.sh）建置 DIME.FEP、DIMESET.EXE 與 dime.sis
epoc: tables codepages conv $(FONTS)/B5_16.FNT
	frontends/epoc/build.sh
	@mkdir -p build/epoc/dist
	cp $$EPOCROOT/epoc32/release/marm/rel/dime.fep build/epoc/dist/DIME.FEP
	cp $$EPOCROOT/epoc32/release/marm/rel/dimeset.exe build/epoc/dist/DIMESET.EXE
	cp $$EPOCROOT/epoc32/release/marm/rel/dimepop.exe build/epoc/dist/DIMEPOP.EXE
	cp $$EPOCROOT/epoc32/release/marm/rel/dimejoin.exe build/epoc/dist/DIMEJOIN.EXE
	cp $$EPOCROOT/epoc32/release/marm/rel/dimeconv.exe build/epoc/dist/DIMECONV.EXE
	cp build/conv/*.DCT build/epoc/dist/
	cp build/tables/PHRASE.DTB build/tables/ASSOC.DTB build/cp/CP950.DTB build/epoc/dist/
	python3 tools/mkhiifont.py --epoc $(FONTS)/B5_16.FNT -o build/epoc/dist/DIMEGLY.BIN
	cp frontends/epoc/DIME.CFG build/epoc/dist/
	python3 -c "import sys; sys.stdout.buffer.write(b''.join(l for l in open('frontends/epoc/dime.pkg', 'rb') if l.isascii()))" > build/epoc/dist/dime.pkg
	cd build/epoc/dist && rm -f dime.sis && $(MAKESIS) dime.pkg dime.sis && test -s dime.sis
.PHONY: epoc

# 精品點陣體 7x7、9x9（SIL OFL 1.1）-> DIMEGLY2：EPOC 用 Unicode 排序、PalmOS 用 Big5 排序
# BoutiqueBitmap 7x7 and 9x9 as DIMEGLY2, in Unicode order for EPOC and Big5 order for Palm OS
# BB7 / BB9 = 字型的 .ttf 路徑；轉出來的檔案散布時請附字型的 OFL.txt
BB7 ?= BoutiqueBitmap7x7/BoutiqueBitmap7x7_1.71.ttf
BB9 ?= BoutiqueBitmap9x9/BoutiqueBitmap9x9_1.93.ttf
# 俐方體11號 Cubic 11（SIL OFL 1.1，沒有保留名稱）：字身 11×11，格子 13×14 / 11x11 body in a 13x14 cell
CUBIC11 ?= Cubic-11/fonts/ttf/Cubic_11.ttf
glyphs:
	@mkdir -p build/gly
	python3 tools/mkglyph.py $(BB9) -o build/gly/DIMEGLY-9x9.BIN
	python3 tools/mkglyph.py $(BB7) -o build/gly/DIMEGLY-7x7.BIN
	python3 tools/mkglyph.py $(BB9) --native big5eten -o build/gly/GLYPH-9x9.BIN
	python3 tools/mkglyph.py $(BB7) --native big5eten -o build/gly/GLYPH-7x7.BIN
	python3 tools/dtb2pdb.py build/gly/GLYPH-9x9.BIN -o build/gly/GLYPH-9x9.PDB --name "DIME GLYPH"
	python3 tools/dtb2pdb.py build/gly/GLYPH-7x7.BIN -o build/gly/GLYPH-7x7.PDB --name "DIME GLYPH"
	python3 tools/mkglyph.py $(CUBIC11) -o build/gly/DIMEGLY-11.BIN
	python3 tools/mkglyph.py $(CUBIC11) --native big5eten -o build/gly/GLYPH-11.BIN
	python3 tools/dtb2pdb.py build/gly/GLYPH-11.BIN -o build/gly/GLYPH-11.PDB --name "DIME GLYPH"
build/glytest: $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/epoc/epglue.c tests/glytest.c
	$(CC) $(CFLAGS) $(WARN) $(INC) -Ifrontends/uefi -Ifrontends/epoc -o $@ $(CORE) frontends/dos/doskey.c frontends/uefi/efikey.c frontends/epoc/epglue.c tests/glytest.c
test-glyphs: build/glytest glyphs
	python3 tests/glycheck.py build/gly/DIMEGLY-9x9.BIN build/gly/DIMEGLY-7x7.BIN build/gly/DIMEGLY-11.BIN build/gly/GLYPH-9x9.BIN build/gly/GLYPH-11.BIN
.PHONY: glyphs test-glyphs
