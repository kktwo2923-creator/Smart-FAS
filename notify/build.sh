#!/bin/sh
# Host build only: no adb, deployment, installer, or execution on Android.
set -eu
cd -- "$(dirname -- "$0")"
sdk=${ANDROID_SDK_ROOT:-${ANDROID_HOME:-/opt/android-sdk}}
android_jar=${ANDROID_JAR:-$sdk/platforms/android-36/android.jar}
d8_jar=${D8_JAR:-$sdk/build-tools/36.0.0/lib/d8.jar}
output=.build/java
[ -r "$android_jar" ] && [ -r "$d8_jar" ] || {
    echo 'Set ANDROID_JAR and D8_JAR (or ANDROID_SDK_ROOT).' >&2; exit 2;
}
mkdir -p "$output/stubs" "$output/classes"
# Keep new host temporary/build files here.
export TMPDIR="$PWD/$output"
javac -encoding UTF-8 --release 8 -Xlint:all -Werror -cp "$android_jar" \
    -d "$output/stubs" compile-only/android/app/ITransientNotificationCallback.java
javac -encoding UTF-8 --release 8 -Xlint:all -Werror -cp "$android_jar:$output/stubs" \
    -d "$output/classes" src/smartfas/notify/RootToast.java
jar cf "$output/input.jar" -C "$output/classes" smartfas/notify
jar cf "$output/compile-stubs.jar" -C "$output/stubs" android/app
rm -f "$output/smartfas-root-toast.jar"
java -Djava.io.tmpdir="$PWD/$output" -cp "$d8_jar" com.android.tools.r8.D8 \
    --release --min-api 30 --lib "$android_jar" --classpath "$output/compile-stubs.jar" \
    --output "$output/smartfas-root-toast.jar" "$output/input.jar"
unzip -p "$output/smartfas-root-toast.jar" classes.dex > "$output/fas-toast.dex.tmp"
mv "$output/fas-toast.dex.tmp" "$output/fas-toast.dex"
printf '%s\n' "$PWD/$output/fas-toast.dex"
