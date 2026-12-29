# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# AlphaSmart NEO 前端。需要 Betawise SDK（含它自己的工具鏈）和 DTRE 的原始碼；字型 applet 在 DTRE 建置。
# AlphaSmart NEO frontend.  Needs the Betawise SDK with its own toolchain and the DTRE sources; the
# font applets are built in DTRE.
#
#   make sources
#   make -C frontends/neo BETAWISE=/path/to/betawise DTRE=/path/to/dtre
BETAWISE ?= ../../../betawise
DTRE ?= ../../../dtre
DATA ?= ../../build/ext/McBopomofo/Source/Data/data.txt
# 出廠時的 NEO 約剩 750 KB，要保留所有原廠 applet 就用 LIMIT=327680，也不裝聯想詞
# A NEO as shipped has about 750 KB free; to keep every original applet use LIMIT=327680 and leave
# the associated phrases out.
LIMIT ?= 409600
DIME := $(abspath ../..)
OUT := $(DIME)/build/neo

ifeq ($(APPLET),)

.PHONY: all edit dict dict1 assoc clean
all: edit dict dict1 assoc
edit:
	+$(MAKE) APPLET=edit BUILD=$(OUT)/edit $(OUT)/DimeEdit.OS3KApp
# 標準詞庫（400 KB）與只有單字的小詞庫，擇一安裝 / the standard dictionary and a small one with single characters only; install either
dict: $(OUT)/DICT.DTB
	+$(MAKE) APPLET=dict NAME=DimeDict TITLE="DIME Dictionary" TABLE=$< BUILD=$(OUT)/dict $(OUT)/DimeDict.OS3KApp
dict1: $(OUT)/DICT1.DTB
	+$(MAKE) APPLET=dict NAME=DimeDict1 TITLE="DIME Dictionary small" TABLE=$< BUILD=$(OUT)/dict1 $(OUT)/DimeDict1.OS3KApp
assoc: $(OUT)/ASSOC.DTB
	+$(MAKE) APPLET=dict NAME=DimeAssoc ID=DIME_NEO_ID_ASSOC TITLE="DIME Associated Phrases" TABLE=$< BUILD=$(OUT)/assoc $(OUT)/DimeAssoc.OS3KApp
$(OUT)/DICT.DTB: LIM = $(LIMIT)
$(OUT)/DICT1.DTB: LIM = 0
$(OUT)/DICT.DTB $(OUT)/DICT1.DTB: $(DATA) ../../tools/dimec.py
	mkdir -p $(OUT)
	python3 ../../tools/dimec.py phrase $(DATA) --charset big5eten --limit $(LIM) --be -o $@
$(OUT)/ASSOC.DTB: $(DATA) ../../tools/dimec.py
	mkdir -p $(OUT)
	python3 ../../tools/dimec.py assoc $(DATA) --charset big5eten --be -o $@
clean:
	rm -rf $(OUT)

else

ifeq ($(APPLET),edit)
CPPFLAGS += -I$(DIME)/core/include -I$(DIME)/core/src -I$(DTRE)/core/include -I$(DTRE)/frontends/neo -I.
OBJ = $(addprefix $(BUILD)/,DimeEdit.o doc.o dime.o dime_phrase.o dime_table.o dime_util.o dtre_neo.o dtre_font.o)
TARGET = $(OUT)/DimeEdit.OS3KApp
else
ID ?= DIME_NEO_ID_DICT
CPPFLAGS += -I. -DDICT_ID=$(ID) -DDICT_TITLE='"$(TITLE)"' -DDICT_FILE='"$(TABLE)"'
OBJ = $(BUILD)/DimeDict.o $(BUILD)/dictdata.o
TARGET = $(OUT)/$(NAME).OS3KApp
OS3K_CRT = minimal
endif
include $(BETAWISE)/Makefile.common
# Betawise 的 GCC 不管對齊，會把逐位元組的讀寫併成 word，在 68000 的奇數位址就當掉；關掉做這件事的兩個最佳化
# Betawise's GCC ignores alignment and merges byte accesses into words, which fault at odd addresses
# on a 68000.  These turn off the two passes that do it.
CFLAGS += -fno-expensive-optimizations -fno-store-merging

HDRS = $(wildcard *.h $(DIME)/core/include/*.h $(DIME)/core/src/*.h $(DTRE)/core/include/*.h $(DTRE)/frontends/neo/*.h)
define rule
$(BUILD)/%.o: $(1)/%.c $(HDRS)
	@mkdir -p $$(@D)
	$$(CC) $$(CPPFLAGS) $$(CFLAGS) -c $$< -o $$@
endef
$(foreach d,. $(DIME)/core/src $(DTRE)/frontends/neo $(DTRE)/core/src,$(eval $(call rule,$(d))))
$(BUILD)/dictdata.o: dictdata.S $(TABLE)
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

endif
