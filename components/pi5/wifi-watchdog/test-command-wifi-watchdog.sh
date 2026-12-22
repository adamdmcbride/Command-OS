#!/usr/bin/env bash
# Offline test for command-wifi-watchdog --reset and --power-cycle on a fake /sys with stub ip,
# ping, modprobe and sleep. Both machines: the Pi (brcmfmac on SDIO) and the MacBook (wl on PCIe).
# No device access, no root. Prints "command-wifi-watchdog tests: N passed, 0 failed".
set -u
here=$(cd "$(dirname "$0")" && pwd)
W=$here/command-wifi-watchdog
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
pass=0 fail=0
ok(){ if eval "$2"; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL: $1"; tail -5 "$t/calls" "$t/out" 2>/dev/null; fi; }
mkdir -p "$t/stubs"
cat > "$t/stubs/ip" <<'EOF'
#!/bin/sh
echo "default via 192.168.0.1 dev $7 proto dhcp"
EOF
# The gateway answers once the fix named in $T/fix has been applied.
cat > "$t/stubs/ping" <<'EOF'
#!/bin/bash
echo "ping $*" >> "$T/calls"
case $(cat "$T/fix") in
reload) grep -q "^modprobe \(wl\|brcmfmac\)$" "$T/calls" ;;
power) [[ $(cat "$T/sys/bus/pci/rescan" 2>/dev/null) == 1 ]] || grep -q "^1001100000.mmc$" "$T/sys/bus/platform/drivers/sdhci-brcmstb/bind" 2>/dev/null ;;
*) false ;;
esac
EOF
printf '#!/bin/sh\necho "modprobe $*" >> "$T/calls"\n' > "$t/stubs/modprobe"
printf '#!/bin/sh\n:\n' > "$t/stubs/sleep"
chmod +x "$t/stubs/"*
export T=$t COMMAND_WIFI_SYS=$t/sys COMMAND_WIFI_PATH=$t/stubs:/usr/bin:/bin
machine(){ # machine pi|mac: a fresh fake /sys
    rm -rf "$t/sys"; : > "$t/calls"
    if [[ $1 == mac ]]; then
        mkdir -p "$t/sys/bus/pci/devices/0000:03:00.0" "$t/sys/bus/pci/drivers/wl" "$t/sys/module/wl" "$t/sys/class/net/wlp3s0/wireless"
        echo 0x14e4 > "$t/sys/bus/pci/devices/0000:03:00.0/vendor"; echo 0x43a0 > "$t/sys/bus/pci/devices/0000:03:00.0/device"
        ln -s ../../../bus/pci/devices/0000:03:00.0 "$t/sys/class/net/wlp3s0/device"
        ln -s ../../drivers/wl "$t/sys/bus/pci/devices/0000:03:00.0/driver"
        mkdir -p "$t/sys/class/net/enp0s20u1"   # the USB Ethernet: not wireless
    else
        mkdir -p "$t/sys/bus/sdio/drivers/brcmfmac" "$t/sys/devices/mmc1" "$t/sys/class/net/wlan0/wireless" \
            "$t/sys/bus/platform/drivers/sdhci-brcmstb/1001100000.mmc"
        ln -s ../../../devices/mmc1 "$t/sys/class/net/wlan0/device"
        ln -s ../../bus/sdio/drivers/brcmfmac "$t/sys/devices/mmc1/driver"
    fi
}

machine mac; echo reload > "$t/fix"
"$W" --reset > "$t/out" 2>&1; rc=$?
ok "mac: reload of wl brings it back" '[[ $rc == 0 ]] && grep -q "back after driver reload" "$t/out" &&
    grep -q "^modprobe -r wl$" "$t/calls" && grep -q "^modprobe wl$" "$t/calls" && grep -q "ping -q -c1 -W2 -I wlp3s0 192.168.0.1" "$t/calls"'
ok "mac: brcmfmac is not touched" '! grep -q brcmfmac "$t/calls"'
machine mac; echo power > "$t/fix"
"$W" --reset > "$t/out" 2>&1; rc=$?
ok "mac: power cycle removes the PCI device and rescans" '[[ $rc == 0 ]] && grep -q "back after power cycle" "$t/out" &&
    [[ $(cat "$t/sys/bus/pci/devices/0000:03:00.0/remove") == 1 && $(cat "$t/sys/bus/pci/rescan") == 1 ]]'
machine mac; echo power > "$t/fix"; rm -rf "$t/sys/class/net/wlp3s0"
"$W" --reset > "$t/out" 2>&1; rc=$?
ok "mac: interface gone: wl still chosen, the BCM4360 found by its PCI ID" '[[ $rc == 0 ]] &&
    grep -q "PCI 0000:03:00.0" "$t/out" && grep -q "^modprobe wl$" "$t/calls"'
machine mac; echo never > "$t/fix"
"$W" --reset > "$t/out" 2>&1; rc=$?
ok "mac: still silent reports failure" '[[ $rc == 1 ]] && grep -q "still silent after power cycle" "$t/out"'

machine pi; echo reload > "$t/fix"
"$W" --reset > "$t/out" 2>&1; rc=$?
ok "pi: reload of brcmfmac brings it back (unchanged)" '[[ $rc == 0 ]] && grep -q "^modprobe -r brcmfmac_cyw brcmfmac_wcc brcmfmac$" "$t/calls" &&
    grep -q "^modprobe brcmfmac$" "$t/calls" && grep -q -- "-I wlan0 " "$t/calls" && ! grep -q " wl$" "$t/calls"'
machine pi; echo power > "$t/fix"
"$W" --reset > "$t/out" 2>&1; rc=$?
ok "pi: power cycle rebinds the SDIO host" '[[ $rc == 0 ]] && grep -q "back after power cycle" "$t/out" &&
    [[ $(cat "$t/sys/bus/platform/drivers/sdhci-brcmstb/unbind") == 1001100000.mmc ]]'
"$W" --bogus > /dev/null 2>&1; rc=$?
ok "usage error is 64" '[[ $rc == 64 ]]'
echo "command-wifi-watchdog tests: $pass passed, $fail failed"
(( fail == 0 ))
