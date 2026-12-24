#!/bin/bash
set -e
cd "$(dirname "$0")"; LIBS=$1; N=${2:-100000}; A=${ADB:-adb}
SDK=${ANDROID_HOME:-$HOME/Library/Android/sdk}; NDK=${NDK:-$SDK/ndk/28.2.13676358}; D=/data/local/tmp/reftest
W=$(mktemp -d); trap 'rm -r "$W"' EXIT; mkdir -p "$W/gen" "$W/classes"
printf 'package org.elastos.carrier;\npublic final class BuildConfig { public static final boolean DEBUG = false; }\n' > "$W/gen/BuildConfig.java"
JAR=$(ls -d "$SDK"/platforms/android-3* | sort | tail -1)/android.jar
javac -nowarn --release 11 -cp "$JAR" -d "$W/classes" $(find ../../app/src/main/java -name '*.java') "$W/gen/BuildConfig.java" RefTest.java 2>&1 | grep -v '^Note:' || true
"$(ls -d "$SDK"/build-tools/* | sort | tail -1)/d8" --min-api 24 --lib "$JAR" --output "$W" $(find "$W/classes" -name '*.class') 2>/dev/null
"$NDK"/toolchains/llvm/prebuilt/*/bin/aarch64-linux-android24-clang -O2 -shared -fPIC -I../../app/src/main/cpp -I../../app/native-dist/include reftest.c -L"$LIBS" -lcarrierjni -lcarrier -Wl,--allow-shlib-undefined -o "$W/libreftest.so"
$A shell mkdir -p $D; $A push "$LIBS"/*.so "$W/libreftest.so" "$W/classes.dex" $D/ > /dev/null 2>&1
for mode in "$N messages" "$((N / 10)) all"; do
    $A logcat -c; $A shell "cd $D; LD_LIBRARY_PATH=$D CLASSPATH=$D/classes.dex app_process $D RefTest $D/libreftest.so $mode"
    $A logcat -d | sed -n '/local reference table dump/,/global reference table dump/p' | grep -E 'Last|Summary|[0-9]+ of ' | head -12
done
$A shell rm -r $D
