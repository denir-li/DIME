# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# DIME 的 libpayload 前端：libdime.a 與示範 payload / libdime.a and the demo payload
#   make COREBOOT=<coreboot 原始碼> [TEST=1] [DTRE=<dtre 原始碼>]
# 有 DTRE 時，示範 payload 用它顯示文字 / with DTRE the demo uses it for the screen
COREBOOT ?= ../../../coreboot
ROOT     := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
HERE     := $(ROOT)/frontends/libpayload
OUT      ?= $(ROOT)/build/libpayload$(if $(TEST),-test)$(if $(DTRE),-dtre)
CB       := $(abspath $(COREBOOT))
LP       := $(CB)/payloads/libpayload
LPOBJ    := $(OUT)/lp
LPINST   := $(OUT)/libpayload
SRC := $(ROOT)/core/src/dime.c $(ROOT)/core/src/dime_phrase.c $(ROOT)/core/src/dime_table.c $(ROOT)/core/src/dime_util.c \
       $(ROOT)/frontends/dos/doskey.c $(ROOT)/frontends/uefi/efikey.c $(ROOT)/frontends/uboot/termkey.c \
       $(ROOT)/frontends/epoc/epglue.c $(HERE)/lpkey.c $(HERE)/dimelp.c
DEMO := $(OUT)/dimedemo.o
ifneq ($(DTRE),)
DT := $(abspath $(DTRE))
DTSRC := $(DT)/core/src/dtre_font.c $(DT)/core/src/dtre_cell.c $(DT)/core/src/dtre_grid.c $(DT)/frontends/libpayload/dtre_lp.c
DEMO += $(addprefix $(OUT)/,$(notdir $(DTSRC:.c=.o)))
endif
OBJ := $(addprefix $(OUT)/,$(notdir $(SRC:.c=.o)))
INC := $(addprefix -I$(ROOT)/,core/include core/src frontends/dos frontends/uefi frontends/uboot frontends/epoc frontends/libpayload) $(if $(DTRE),-I$(DT)/core/include -I$(DT)/frontends/libpayload -DDIME_DTRE)
VPATH := $(sort $(dir $(SRC) $(DTSRC))) $(HERE)/demo
CFLAGS := -Os -ffunction-sections -fdata-sections -fno-builtin -Wall $(if $(TEST),-DDIME_LP_TEST)
LPGCC = CC="$$(sed -n 's/^CC_x86_32:=//p;s/^GCC_CC_x86_32:=//p' $(LPOBJ)/xcompile | head -1)" $(LPINST)/bin/lpgcc

all: $(OUT)/libdime.a $(OUT)/dimedemo.elf

$(LPINST)/bin/lpgcc: $(HERE)/lp.config
	mkdir -p $(OUT)
	cp $(HERE)/lp.config $(OUT)/lp.defconfig
	$(MAKE) -C $(LP) obj=$(LPOBJ) DOTCONFIG=$(OUT)/lp.dotconfig KBUILD_DEFCONFIG=$(OUT)/lp.defconfig defconfig
	$(MAKE) -C $(LP) obj=$(LPOBJ) DOTCONFIG=$(OUT)/lp.dotconfig
	$(MAKE) -C $(LP) obj=$(LPOBJ) DOTCONFIG=$(OUT)/lp.dotconfig DESTDIR=$(OUT) install

$(OUT)/%.o: %.c $(LPINST)/bin/lpgcc $(HERE)/dimelp.h $(HERE)/lpkey.h $(ROOT)/core/include/dime.h
	$(LPGCC) $(CFLAGS) $(INC) -c -o $@ $<
$(OUT)/libdime.a: $(OBJ)
	rm -f $@; ar rcs $@ $(OBJ)
$(OUT)/dimedemo.elf: $(DEMO) $(OUT)/libdime.a
	$(LPGCC) -o $@ $^
clean:
	rm -rf $(OUT)
.PHONY: all clean
