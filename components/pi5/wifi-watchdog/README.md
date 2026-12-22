# WiFi watchdog (Pi 5 and MacBookPro11,1)

On 2026-12-18 the Pi's CYW43455 WiFi stopped passing traffic during a desktop-switch test
while NetworkManager still showed it connected. `brcmfmac` later logged `-110` timeouts and
never recovered, so the Pi stayed off the network until it was power-cycled.

`command-wifi-watchdog` pings the WiFi default gateway every 10 s. After 60 s with no answer it
reloads `brcmfmac`; if the gateway is still silent 45 s later it power-cycles the chip by
rebinding SDIO host `1001100000.mmc` to `sdhci-brcmstb`. It recovers at most once every
5 minutes and does nothing while there is no WiFi default route (NetworkManager is then
already reconnecting). Each action is logged to the journal.

**The MacBook.** The same script runs on the MacBookPro11,1's BCM4360 (14e4:43a0) with Broadcom's
`wl` driver, from the boot file at `/run/command-os/lib/command-wifi-watchdog` with a drop-in for
its unit ([../../intel/macbookpro11/run](../../intel/macbookpro11/run)). It finds the wireless
interface and its driver itself. For `wl`, the reload is `modprobe -r wl; modprobe wl`, and the
power cycle removes the PCI device and rescans the bus. If the interface vanished, a loaded `wl`
module still selects the Mac method and the chip is found by its PCI ID. The Pi keeps its
`wlan0`/brcmfmac/SDIO path unchanged. `test-command-wifi-watchdog.sh` checks both on a fake
`/sys` (8 passed on macOS and on the Linux builder, 2026-12-18). Not run on either machine:
the Mac's WiFi has not been tested at all yet.

`install.sh ROOT` installs and enables it on the Pi; both image builds call it. `install.sh /` on a running Command OS also starts it. `command-wifi-watchdog
--reset` runs one recovery immediately, for testing.

## Optional Pi watcher

`watch.rs` implements the automatic decision loop for the built-in
`wlan0` on Pi 5. The default image and the Intel Mac still use the existing
script. The Rust watcher reads the kernel IPv4 main route table and checks
the interface index on both sides of the read. For a single ordinary default
gateway it starts just one numeric ping per poll. Only exit 1 counts toward
the six misses. Other errors, route loss, gateway changes or a new interface
break the streak. The five-minute cooldown uses monotonic time.

Before requesting the existing `--reset` action, the watcher confirms the
brcmfmac SDIO device and expected host, checks the gateway with `ip` and
requires the same route and index again. It declines ambiguous, multipath
and on-link defaults. There is no IPv6, policy routing or renamed-interface
support. A gateway that permanently filters ICMP can still cause false
recoveries. The existing reload and power-cycle procedure runs unchanged.

Build in an isolated Linux ARM64 workspace. The tests inject outcomes and
the image installer only stages the selected watcher in a disposable root.

```sh
rustc --edition=2021 -Dwarnings -O --test watch.rs -o "$out/wifi-tests"
"$out/wifi-tests"
rustc --edition=2021 -Dwarnings -O watch.rs -o "$out/wifi-watch"
bash test-command-wifi-watchdog.sh
mkdir -p "$out/root/etc/systemd/system"
bash install.sh "$out/root" "$out/wifi-watch"
bash install.sh "$out/root"   # restore the default unit
```

The optional installer argument refuses the live root. Check the actual
SDIO parent, interface, gateway, and `/usr/bin/{ping,ip}` on the target
before a separate field trial. No firmware recovery or network timing
was measured by these tests.
