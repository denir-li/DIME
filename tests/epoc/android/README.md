<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# MAME for Android (Psion / OsariS only, 2026-12-24)

**English** | [正體中文](README.zh-TW.md)

This uses the `android-project` from the official MAME source, plus the six CF and serial patches in `../mame-upstream/` and the three patches in this directory (`0001` touch, `0002` diagnostics when no ROM is found, `0003` search every storage location; applied last). arm64-v8a, Android 7.0 (API 24) or later.

**Status**: the first build loaded OsariS on a Gemini PDA but had no touch (user report, 2026-12-24). After installing the second build over it, the report was that the ROM could not be found (the files were still there); the cause is not established, and the touch default had also been put in the wrong place, so it had no effect. The diagnostics of the third build showed the program looking in `/storage/emulated/0/Android/data/org.mamedev.mame.psion/files`, which had no `roms` directory, so the files the user saw were elsewhere (presumably the microSD card, not confirmed). The fourth build creates `roms` in every storage location at startup and searches all of them. **The fourth build passed on a Gemini PDA (user report, 2026-12-24)**: OsariS loads normally and touch works. The ROM was then on both internal storage and the SD card, so "SD card only" has not been verified separately on hardware. Other phones, the serial port and the CF card have not been tested on Android.

## Versions

MAME master `01736f8a` plus ten patches, SDL 3.4.12 (must be the same version as the Java files in `android-project`), NDK r30, build-tools 35, platform 35.

## Building

```sh
export ANDROID_NDK_HOME=/path/to/android-ndk-r30
# 1. SDL3
git clone --depth 1 -b release-3.4.12 https://github.com/libsdl-org/SDL.git
cmake -S SDL -B sdl-build -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release \
  -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_ANDROID_JAR=OFF -DCMAKE_INSTALL_PREFIX=$PWD/sdl-arm64
cmake --build sdl-build -j2 && cmake --install sdl-build
# 2. MAME (in the mame directory; about 10 minutes on two cores)
make -j2 android-arm64 SUBTARGET=psion \
  SOURCES=src/mame/psion/psion5mx.cpp,src/mame/psion/osaris.cpp,src/mame/psion/psion5.cpp \
  SDL_INSTALL_ROOT=/path/to/sdl-arm64 NOWERROR=1 TOOLS=0 REGENIE=1
# 3. APK
MAME=/path/to/mame BT=/path/to/build-tools/android-15 JAR=/path/to/android-35/android.jar KS=debug.keystore ./mkapk.sh mame-psion-arm64.apk
```

If Google Maven is reachable, step 3 can use the official `android-project/gradlew` instead. `mkapk.sh` is for environments that cannot reach it; it changes the applicationId to `org.mamedev.mame.psion` so that the official MAME is not overwritten. Create the keystore with `keytool`, password `android`, alias `androiddebugkey`; after changing the keystore, uninstall the old app before updating.

## Where to put the ROMs

Start the program once so that it creates its folders, then put the ROMs in `Android/data/org.mamedev.mame.psion/files/roms/<machine>/`; the file names are in the table in [`../README.md`](../README.md). The built-in file manager of Android 11 and later usually cannot enter this directory, so use USB or adb:

```sh
adb install mame-psion-arm64.apk
adb push roms /sdcard/Android/data/org.mamedev.mame.psion/files/
```

The ROMs are copyrighted: they are neither in the repository nor in the APK. If you distribute the APK, MAME's GPL requires you to provide the corresponding source, patches included.

## Touch

The touch panel of an EPOC machine is a "lightgun" input in MAME. There were three reasons why the first build had no touch:

1. MAME controls the lightgun with the keyboard by default (`lightgun_device keyboard`), so the pointer device was not enabled. The patch changes the Android default to `lightgun` (it has to be set in the constructor of `sdl_options`; `osd_setup_osd_specific_emu_options` is only used when saving settings). If a `mame.ini` has already been saved, the old value overrides the new default and has to be changed by hand to `lightgun_device lightgun`.
2. Lightgun coordinates were computed from the whole window without subtracting the black borders, so taps landed off target on the Gemini's 2:1 screen. The patch converts them from where the emulated screen actually is.
3. On Android, MAME turned on SDL's relative mouse mode, in which SDL drops touch motion events, so dragging was impossible. The patch leaves it off on Android.

A keyboard-controlled cursor disappears over the side button areas because it is drawn on the emulated screen and the button artwork covers it; touch is not affected.

**Testing**: the Linux SDL3 build of the same code, a 2160x1080 window, operated with the pointer. The last run started from the system menu without any options, and WORD on the OsariS could be clicked. Earlier runs with `-lightgun_device lightgun` checked WORD, MAIN MENU and EXTRAS on the OsariS and Word and Menu on the 5mx, all correct; a line dragged in Sketch on the OsariS had its end points where the pointer was. SDL turns finger touches into pointer events, and that part has been confirmed on the Gemini PDA.

## OsariS with a CF card (2026-12-24)

Put an image made by `mkcf.sh` in `cf/dime-cf.chd` in the app's folder, plus `ini/osaris.ini` with one line: `hard cf/dime-cf.chd`.
When OsariS is chosen from the menu, MAME reads this ini and inserts the card (the Android build does `chdir` to the app folder on external storage at startup, and `ini/` is on the search path).
Card layout: `\Dime\DIMEPOP.EXE`; tables, font and `DIME.CFG` in `\System\Fep\`.

The same procedure was tested with the Linux SDL3 build (menu, touch, keyboard): "DIME" appears as D:, and after starting DIMEPOP, Ctrl+Space and `w96j0` with Space show 「台灣」 on the bar.
Sending text into a document was not tested again this time; a real Android device has not been tested.
