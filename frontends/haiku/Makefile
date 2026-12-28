# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# 在 Haiku 上建置 dime 輸入法附加元件 / build the dime input method on Haiku
#   make && make install   （input_server 會自動載入新檔，不必重啟 / input_server loads it by itself）
CORE = ../../core
SRC  = $(wildcard $(CORE)/src/*.c) ../dos/doskey.c ../uefi/efikey.c hkglue.c
INC  = -I$(CORE)/include -I$(CORE)/src -I../dos -I../uefi -I.
DEST = $(shell finddir B_USER_NONPACKAGED_ADDONS_DIRECTORY)/input_server/methods

dime: $(SRC) DimeMethod.cpp
	gcc -c -O2 -fPIC $(INC) $(SRC)
	g++ -O2 -fPIC -Wno-multichar $(INC) -shared -o dime DimeMethod.cpp *.o -lbe
install: dime
	mkdir -p $(DEST) $(shell finddir B_USER_SETTINGS_DIRECTORY)/dime
	# 不能直接覆寫：input_server 正在用舊檔，程式碼被換掉會當掉。先放旁邊（同一個磁碟區）再更名
	# never overwrite in place: input_server has the old file mapped and would crash; rename instead
	cp dime $(DEST)/../.dime.new && mv -f $(DEST)/../.dime.new $(DEST)/dime
clean:
	rm -f *.o dime
