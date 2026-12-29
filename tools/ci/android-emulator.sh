#!/bin/bash
# Start a headless x86_64 emulator on a KVM runner.  Usage: android-emulator.sh <log file>
# sdkmanager verifies its own downloads. It takes no version pin for a system image or the emulator:
# the versions it installed are printed.
set -euo pipefail

API=34
IMAGE="system-images;android-$API;default;x86_64"
SDK_BIN="$ANDROID_HOME/cmdline-tools/latest/bin"
export ANDROID_AVD_HOME="$HOME/.android/avd"
LOG=$1

echo 'KERNEL=="kvm", GROUP="kvm", MODE="0666", OPTIONS+="static_node=kvm"' \
    | sudo tee /etc/udev/rules.d/99-kvm4all.rules > /dev/null
sudo udevadm control --reload-rules
sudo udevadm trigger --name-match=kvm
sudo udevadm settle
[ -w /dev/kvm ] || { echo "FAIL: /dev/kvm is not writable"; exit 1; }

yes | "$SDK_BIN/sdkmanager" --licenses > /dev/null || true
"$SDK_BIN/sdkmanager" "platform-tools" "emulator" "$IMAGE" > /dev/null
"$SDK_BIN/sdkmanager" --list_installed | grep -E 'emulator|platform-tools|system-images'

mkdir -p "$ANDROID_AVD_HOME"
echo no | "$SDK_BIN/avdmanager" create avd --force -n ci -k "$IMAGE" -d pixel_5

export PATH="$ANDROID_HOME/platform-tools:$PATH"
nohup "$ANDROID_HOME/emulator/emulator" -avd ci -no-window -no-audio -no-boot-anim -no-snapshot \
    -no-metrics -gpu swiftshader_indirect -camera-back none -memory 3072 > "$LOG" 2>&1 &

timeout 300 adb wait-for-device
for _ in $(seq 1 120); do
    [ "$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break
    sleep 5
done
[ "$(adb shell getprop sys.boot_completed | tr -d '\r')" = 1 ] || { echo "FAIL: no boot in 10 min"; exit 1; }
adb shell input keyevent 82   # close the lock screen
