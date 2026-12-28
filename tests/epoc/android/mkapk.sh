#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
# mkapk.sh - 不用 Gradle，把 MAME 的 android-project 打包成 APK（aapt2、javac、d8、zipalign、apksigner）
# pack MAME's android-project into an APK without Gradle
#   MAME=mame目錄 BT=build-tools目錄 JAR=android.jar KS=keystore ./mkapk.sh OUT.apk
set -eu
: "${MAME:?}" "${BT:?}" "${JAR:?}" "${KS:?}"
APPID=${APPID:-org.mamedev.mame.psion}; LABEL=${LABEL:-MAME Psion}
out=$(realpath -m "$1"); main=$MAME/android-project/app/src/main
W=$(mktemp -d); trap 'rm -rf "${W:?}"' EXIT
mkdir -p "$W/res" "$W/gen" "$W/cls" "$W/dex" "$W/assets/language" "$W/root/lib/arm64-v8a"
cp -r "$main/res/." "$W/res/"
sed -i "s|\(name=\"app_name\">\)[^<]*|\1$LABEL|" "$W/res/values/strings.xml"
# Gradle 會補上 package 和 extractNativeLibs / Gradle normally adds these two
sed -e 's|<manifest |<manifest package="org.mamedev.mame" |' \
    -e 's|<application |<application android:extractNativeLibs="true" |' "$main/AndroidManifest.xml" > "$W/AndroidManifest.xml"
cp -r "$MAME/bgfx" "$W/assets/"
(cd "$MAME/language" && find . -name '*.mo' -exec cp --parents {} "$W/assets/language" \;)
"$BT/aapt2" compile --dir "$W/res" -o "$W/res.zip"
"$BT/aapt2" link -I "$JAR" --manifest "$W/AndroidManifest.xml" --rename-manifest-package "$APPID" \
	--min-sdk-version 24 --target-sdk-version 35 --java "$W/gen" -A "$W/assets" -o "$W/base.apk" "$W/res.zip"
find "$main/java" "$W/gen" -name '*.java' > "$W/src.txt"
javac -nowarn --release 17 -encoding UTF-8 -cp "$JAR" -d "$W/cls" @"$W/src.txt"
"$BT/d8" --release --min-api 24 --lib "$JAR" --output "$W/dex" $(find "$W/cls" -name '*.class')
cp "$main"/libs/arm64-v8a/*.so "$W/root/lib/arm64-v8a/"
cp "$W/dex/classes.dex" "$W/root/"
(cd "$W/root" && zip -qr "$W/base.apk" classes.dex lib)
rm -f "$out"
"$BT/zipalign" -P 16 4 "$W/base.apk" "$out"
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:android --ks-key-alias androiddebugkey "$out"
"$BT/apksigner" verify --print-certs "$out"
