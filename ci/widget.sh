#!/usr/bin/env bash
# CI only. Install the release APK before this test on the API 34 AVD.
set -euo pipefail
cd "$(dirname "$0")"
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:?}}
bt=$(find "$sdk/build-tools" -mindepth 1 -maxdepth 1 -type d | sort -V | tail -1)
jar="$sdk/platforms/android-36/android.jar"
host=ci.ocarina.widgetcheck
app=dev.ocarinanative.zbes
[[ $(adb get-serialno) =~ ^emulator-[0-9]+$ ]]
[[ $(adb shell getprop ro.build.version.sdk | tr -d '\r') == 34 ]]
tmp=$(mktemp -d)
installed=0
cleanup() {
    if (( installed )); then
        adb shell appwidget revokebind --package "$host" --user 0 || true
        adb uninstall "$host" || true
    fi
    rm -rf "$tmp"
}
trap cleanup EXIT
mkdir "$tmp/classes"
javac --release 11 -classpath "$jar" -d "$tmp/classes" Host.java
"$bt/d8" --lib "$jar" --min-api 34 --output "$tmp" "$tmp"/classes/ci/ocarina/widgetcheck/*.class
"$bt/aapt2" link -I "$jar" --manifest AndroidManifest.xml -o "$tmp/host.apk"
(cd "$tmp" && zip -q host.apk classes.dex)
"$bt/zipalign" -f 4 "$tmp/host.apk" "$tmp/aligned.apk"
keytool -genkeypair -keystore "$tmp/host.jks" -storepass android -keypass android \
    -alias host -keyalg RSA -keysize 2048 -validity 1 -dname 'CN=Temporary Widget CI'
"$bt/apksigner" sign --ks "$tmp/host.jks" --ks-pass pass:android "$tmp/aligned.apk"
adb install "$tmp/aligned.apk"
installed=1
adb shell appwidget grantbind --package "$host" --user 0
adb shell wm dismiss-keyguard
adb shell am start -W -n "$host/.Host"
pid=$(adb shell pidof "$host" | tr -d '\r')
[[ "$pid" =~ ^[0-9]+$ ]]
for i in {1..60}; do
    ready=$(adb logcat -d --pid="$pid" -v raw -s OCWidgetCI:I | tr -d '\r' | tail -1)
    if [[ "$ready" =~ ^READY\ ([0-9]+)\ ([0-9]+)$ ]]; then
        x=${BASH_REMATCH[1]}
        y=${BASH_REMATCH[2]}
        break
    fi
    sleep 0.2
done
sleep 0.35 # allow the system activity transition to finish
adb exec-out screencap -p > /tmp/widget.png
if [[ -z ${x:-} ]]; then
    adb shell dumpsys appwidget
    adb logcat -d -t 150
    exit 1
fi
activity=$(adb shell cmd package resolve-activity --brief -a android.intent.action.MAIN \
    -c android.intent.category.LAUNCHER "$app" | tr -d '\r' | tail -1)
[[ "$activity" == "$app/"* ]]
adb shell wm size
echo "Tap widget at $x $y"
adb shell input tap "$x" "$y"
for i in {1..50}; do
    state=$(adb shell dumpsys activity activities)
    if grep -E 'mResumedActivity|topResumedActivity|ResumedActivity:' <<<"$state" | grep -F "$activity"; then
        adb logcat -b main -d -s OCWidgetBounds:I | tail -8
        echo "PASS widget bound and opened $activity"
        exit 0
    fi
    sleep 0.2
done
adb logcat -d -t 800 | grep -Ei 'OCWidget|ActivityTaskManager|RemoteViews|PendingIntent|FATAL EXCEPTION' | tail -40 || true
echo "Widget did not open $activity" >&2
adb shell dumpsys window | grep -E 'mCurrentFocus|mFocusedApp' || true
exit 1
