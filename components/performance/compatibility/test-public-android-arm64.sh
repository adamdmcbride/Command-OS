#!/bin/bash
# Run as root exclusively inside the disposable ARM test VM.
set -euo pipefail
digest=sha256:46478a567194aed24cd0877d4434a9e58b534d4aad30931eb21999a52f2ce131
image=docker.io/redroid/redroid@$digest
uname -a
grep -E 'CONFIG_ANDROID_BINDER' "/boot/config-$(uname -r)"
modprobe binder_linux devices=binder,hwbinder,vndbinder
ls -l /dev/binder /dev/vndbinder /dev/hwbinder
podman pull "$image"
# Use Android's loopback ADB only. No TCP port is opened on the guest or host.
podman run -d --privileged --network=none --name android-arm64-calculator -v /mnt/fixtures:/fixtures:ro "$image" androidboot.use_memfd=true androidboot.redroid_gpu_mode=guest androidboot.redroid_width=640 androidboot.redroid_height=480 androidboot.redroid_dpi=160 androidboot.redroid_fps=10
# The image's own /system/etc/ueventd.rc declares these process-visible nodes 0666.
# Apply those permissions inside the container. Host device nodes stay 0600.
podman exec android-arm64-calculator /system/bin/chmod 0666 /dev/binder /dev/hwbinder /dev/vndbinder
for ((i=0;i<60;i++)); do
   state=$(podman exec android-arm64-calculator /system/bin/getprop sys.boot_completed 2>/dev/null || true)
   [[ $state == 1 ]] && break
   if ! podman container exists android-arm64-calculator || [[ $(podman inspect -f '{{.State.Running}}' android-arm64-calculator) != true ]]; then break; fi
   sleep 2
done
podman inspect -f 'container_running={{.State.Running}} exit={{.State.ExitCode}}' android-arm64-calculator
podman logs --tail=12 android-arm64-calculator || :
echo "sys.boot_completed=$state"
if [[ $state != 1 ]]; then
   podman exec android-arm64-calculator /system/bin/getprop | grep -E 'zygote|surfaceflinger|init.svc.servicemanager|sys.boot|init.svc.hwservicemanager|init.svc.installd' || :
   exit 1
fi
android() { podman exec android-arm64-calculator /system/bin/sh -c "$1"; }
android 'getprop ro.build.version.release; getprop ro.product.cpu.abi'
# PackageManager requires a guest-local path with the appropriate permissions.
android 'cp /fixtures/calculator.apk /data/local/tmp/calculator.apk && chmod 0644 /data/local/tmp/calculator.apk && pm install -r /data/local/tmp/calculator.apk'
activity=$(android 'cmd package resolve-activity --brief org.fossify.math | tail -1')
if [[ $activity != */* ]]; then activity=$(android 'cmd package resolve-activity --brief org.fossify.calculator | tail -1'); fi
[[ $activity == */* ]]
echo "activity=$activity"
android "am start -W -n $activity"
android 'dumpsys activity activities | grep -m1 -E "topResumedActivity|mResumedActivity"'

android 'cmd input tap 193 353; cmd input tap 449 404; cmd input tap 320 352; cmd input tap 319 405'
sleep .5
podman exec android-arm64-calculator /system/bin/screencap -p > /tmp/command-calculator-result.png
