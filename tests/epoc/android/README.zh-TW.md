<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# Android 版 MAME（只含 Psion／OsariS，2026-12-24）

[English](README.md) | **正體中文**

用 MAME 官方原始碼的 `android-project`，加上 `../mame-upstream/` 的 CF、序列埠六個修補和這個目錄的三個修補（`0001` 觸控、`0002` 找不到 ROM 時的診斷、`0003` 搜尋所有儲存位置，最後套）。arm64-v8a，Android 7.0（API 24）以上。

**狀態**：第一版在 Gemini PDA 上能載入 OsariS，但沒有觸控（使用者回報，2026-12-24）。第二版覆蓋安裝後回報找不到 ROM（檔案還在），原因未確定；而且觸控預設值放錯地方，不會生效。第三版的診斷顯示程式進到 `/storage/emulated/0/Android/data/org.mamedev.mame.psion/files`，但裡面沒有 `roms`，所以使用者看到的檔案在別處（推測是 microSD，未確認）。第四版啟動時在每個儲存位置建立 `roms` 並全部搜尋。**第四版在 Gemini PDA 上實測通過（使用者回報，2026-12-24）**：OsariS 正常載入，觸控可用。當時 ROM 同時放在內部儲存和 SD 卡，所以「只放 SD 卡」還沒有單獨在實機驗證。其他機型、序列埠、CF 卡在 Android 上都還沒測。

## 版本

MAME master `01736f8a`＋十個修補、SDL 3.4.12（要和 `android-project` 裡的 Java 檔同版）、NDK r30、build-tools 35、platform 35。

## 建置

```sh
export ANDROID_NDK_HOME=/path/to/android-ndk-r30
# 1. SDL3
git clone --depth 1 -b release-3.4.12 https://github.com/libsdl-org/SDL.git
cmake -S SDL -B sdl-build -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release \
  -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_ANDROID_JAR=OFF -DCMAKE_INSTALL_PREFIX=$PWD/sdl-arm64
cmake --build sdl-build -j2 && cmake --install sdl-build
# 2. MAME（在 mame 目錄；約 10 分鐘，兩核心）
make -j2 android-arm64 SUBTARGET=psion \
  SOURCES=src/mame/psion/psion5mx.cpp,src/mame/psion/osaris.cpp,src/mame/psion/psion5.cpp \
  SDL_INSTALL_ROOT=/path/to/sdl-arm64 NOWERROR=1 TOOLS=0 REGENIE=1
# 3. APK
MAME=/path/to/mame BT=/path/to/build-tools/android-15 JAR=/path/to/android-35/android.jar KS=debug.keystore ./mkapk.sh mame-psion-arm64.apk
```

能連 Google Maven 時，第 3 步也可以用官方的 `android-project/gradlew`。`mkapk.sh` 是給連不上的環境用的；它把 applicationId 改成 `org.mamedev.mame.psion`，不會蓋掉官方的 MAME。keystore 用 `keytool` 產生，密碼 `android`、別名 `androiddebugkey`；換了 keystore 就要先解除安裝舊的才能更新。

## 放 ROM

先開一次程式，讓它建立資料夾，再把 ROM 放進 `Android/data/org.mamedev.mame.psion/files/roms/<機器>/`，檔名見 [`../README.zh-TW.md`](../README.zh-TW.md) 的表。Android 11 以上手機內建的檔案管理員通常進不了這個目錄，請用 USB 或 adb：

```sh
adb install mame-psion-arm64.apk
adb push roms /sdcard/Android/data/org.mamedev.mame.psion/files/
```

ROM 有著作權，不放在 repo 也不包在 APK 裡。散布 APK 時，依 MAME 的 GPL 要一併提供對應的原始碼（含修補）。

## 觸控

EPOC 機器的觸控面板在 MAME 裡是「光線槍」輸入。第一版不能觸控有三個原因：

1. MAME 預設用鍵盤控制光線槍（`lightgun_device keyboard`），沒有啟用指標裝置。修補把 Android 的預設改成 `lightgun`（要設在 `sdl_options` 的建構函式；`osd_setup_osd_specific_emu_options` 只在存設定時用到）。已經存過 `mame.ini` 的話，舊值會蓋掉新預設，要自己改成 `lightgun_device lightgun`。
2. 光線槍座標用整個視窗換算，沒有扣掉黑邊，Gemini 的 2:1 螢幕會點偏。修補改用模擬螢幕在畫面上的實際位置換算。
3. Android 上 MAME 會開 SDL 的相對滑鼠模式，SDL 這時會丟掉觸控的移動事件，不能拖曳。修補在 Android 上不開。

鍵盤控制的游標到了兩側按鍵區會看不見，是因為游標畫在模擬螢幕上，按鍵的圖板蓋在上面；觸控不受影響。

**測試**：同一套程式的 Linux SDL3 版，2160x1080 視窗，用指標操作。最後一次從系統選單進入、不帶任何參數，OsariS 的 WORD 可以點。之前帶 `-lightgun_device lightgun` 測過 OsariS 的 WORD、MAIN MENU、EXTRAS，以及 5mx 的 Word、Menu 都正確；在 OsariS 的 Sketch 拖曳畫線，端點和指標位置吻合。手指觸控的事件由 SDL 轉成指標事件，這一段已在 Gemini PDA 上確認可用。

## OsariS 加 CF 卡（2026-12-24）

`mkcf.sh` 做出的映像放在應用程式資料夾的 `cf/dime-cf.chd`，另放 `ini/osaris.ini`，內容一行：`hard cf/dime-cf.chd`。
從選單選 OsariS 時 MAME 會讀這個 ini 並自動插卡（Android 版啟動時 `chdir` 到外部儲存的應用程式資料夾，`ini/` 在搜尋路徑裡）。
卡上配置：`\Dime\DIMEPOP.EXE`，字表、字型、`DIME.CFG` 在 `\System\Fep\`。

用 Linux SDL3 版照同樣的流程測過（選單、觸控、鍵盤）：D: 出現「DIME」，執行 DIMEPOP、Ctrl+Space、`w96j0` 空白鍵，列上顯示「台灣」。
這次沒有再測送字進文件；Android 實機尚未測。
