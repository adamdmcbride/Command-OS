# HSW14 package power and temporary clock limits

## Desktop power service

`command-package.service` is an optional system-wide service for the i5-4258U
MacBookPro11,1 running 7.4.0-rc7-command-hsw14. It limits the CPU and Iris
package together. PL1 stays at 15 W. PL2 starts at 20 W when cool, drops to
15 W at 65 °C, and returns to 20 W after five seconds at or below 59 °C.
The original windows remain 27,983,872 µs and 2,440 µs. The optional
`--package-cooling` mode in the unit requests the existing command-cooling
fan boost at 70 °C and releases it at 62 °C. That daemon only boosts on AC.
The power-only alternative is `--package`. Neither mode changes CPU or GPU
clocks, voltages, display settings or the firmware fan mode.

Build from this directory and install with no active clock or power trials.
Keep the existing command-clocks binary available for diagnostics.

```sh
rustc --edition=2021 --test clocks.rs -o /tmp/clock-tests-$$
/tmp/clock-tests-$$
rustc --edition=2021 --target x86_64-unknown-linux-musl -C linker=rust-lld -C strip=symbols -O clocks.rs -o command-package
# On the target with command-package inactive
sudo install -m 755 command-package /usr/local/sbin/command-package
sudo install -m 644 command-package.service /etc/systemd/system/command-package.service
sudo systemctl daemon-reload
sudo systemd-analyze verify /etc/systemd/system/command-package.service
sudo systemctl enable --now command-package.service
sudo /usr/local/sbin/command-package status
sudo journalctl -u command-package.service -b
```

The package must be enabled with the known factory pair of 100 and 125 W.
The service checks both limits each second, reapplies after a firmware reset
to that exact pair, and refuses unexpected settings. The private runtime
marker arms ExecStopPost before the first write. Stopping releases the fan
request and restores the original pair, including after a partial transition.
For a permanent rollback use `sudo systemctl disable --now command-package.service`
and verify the two original limits with the status command above.

Run stock-power comparisons and temporary profiles separately. Stop
command-package first and verify restoration, then start it again after
the last test. A timer or a clock test ending does not restart the service.

## Temporary HSW14 clock limits

This standalone Rust tool targets the i5-4258U MacBookPro11,1 on Command OS HSW14 with the existing Command cooling daemon and test lock. It changes system-wide ceilings for 1–600 seconds. Use one command at a time. Wait for ACTIVE before measuring a workload.

```sh
/usr/local/sbin/command-clocks status
sudo /usr/local/sbin/command-clocks balanced 60
sudo /usr/local/sbin/command-clocks gaming 60
sudo /usr/local/sbin/command-clocks maximum 60
```

| Profile | All CPU policies | Iris max and boost | Cooling |
| --- | ---: | ---: | --- |
| balanced | 2.4 GHz | 600 MHz | Automatic with full fan request if warm |
| gaming | 2.0 GHz | 850 MHz | Full fan request |
| maximum | 2.9 GHz | 1,100 MHz | Full fan request |

The CPU governor stays on schedutil. GPU frequency follows demand. Gaming limits CPU boost to leave more thermal headroom for graphics. Check game timings before adopting it. Maximum uses the standard clock range.

The command requests a transient system unit. To stop early from another terminal, use `sudo systemctl stop command-clocks.service`. Closing the caller may leave the timer running. Check status for four 2900000 kHz CPU ceilings and 1100 MHz graphics maximum and boost after exit. Allow the fan to spin down. If a restoration error appears, suspend further tests and inspect the status and unit logs before continuing.

The worker requires the known stock limits, AC, an unlocked active tty1 desktop for UID 1000, the hardware test lock and ten consecutive samples below 55 °C. It checks fan speed, throttling counters, user-slice OOM kills, desktop state and readbacks. A package reading at or above 75 °C ends the profile and restores the stock limits. This returns control to normal Linux power management. It does not stop a separately launched game. Workloads need their own temperature controls.

The worker arms rollback before the first write. Its normal path restores stock, and systemd runs an independent ExecStopPost on exit if the marker remains. No boot service or persistent policy is installed. Leave the executable in place until the unit has exited. To uninstall afterwards, verify stock status and remove only `/usr/local/sbin/command-clocks`.

## Build

Use Rust 1.89 or newer with the musl target and rust-lld. Run from this directory. Only install on the intended host with the root-owned destination free.

```sh
rustc --edition=2021 --test clocks.rs -o /tmp/clock-tests-$$
/tmp/clock-tests-$$
rustc --edition=2021 --target x86_64-unknown-linux-musl -C linker=rust-lld -C opt-level=2 -C strip=symbols clocks.rs -o command-clocks
sudo install -o root -g root -m 0755 command-clocks /usr/local/sbin/command-clocks
```

## Lab checks

Building with `--cfg diagnostic` enables an isolated range check, a 350 MHz control, and short CPU and offscreen EGL probes using Joint V. The lab executable must be staged as root at `/run/command-clock-test/check` alongside `pulse` built with `c++ -std=c++20 -O2 pulse.cpp -lEGL -lGLESv2 -o pulse` on x86-64 Linux. The probe runs as UID 1000. The diagnostic requires full cooling even for balanced. The range check withdraws requests before running any load. Keep both lab files out of the installed tool. These checks measure clock response and verify a pixel. They do not measure gaming performance or endurance.

## HSW14 package power limits

Use one of `15w`, `20w`, `25w` or `28w` in place of a frequency profile. For example, run `sudo /usr/local/sbin/command-clocks 20w 60` for a 60-second window. The tool requests full cooling during this window. It leaves dynamic CPU and GPU clocks at their stock ranges and changes only the package power limits. Do not combine it with another profile. Nothing is enabled at startup.

The two limits cover the entire processor package including graphics. The tool sets both the long and short constraints to the requested watts, verifies readbacks during the window and leaves time windows unchanged. Short power samples can exceed a time-averaged limit. The worker requires the observed 100 W long, 125 W short, 27,983,872 µs and 2,440 µs baseline, both expected constraint names and an enabled package. It resets short before long and verifies both on completion or early stop. Confirm `package_long_uw=100000000 package_short_uw=125000000` after use. These values are configuration, not measured consumption. See the [Linux powercap interface](https://docs.kernel.org/power/powercap/powercap.html).

The lab-only `--cfg power_test` variant of clocks.rs uses a separate working directory at /run/command-power-test with a root-owned check executable and a pulse.cpp binary built with -DPOWER_TEST and linked to pthread, EGL and GLESv2. On this variant, a duration of 4 starts a four-second CPU and offscreen graphics test. The 30-second workload is restricted to 15 W or 20 W. Other durations only exercise the limits. Lab sampling targets 50 ms, with a 73 °C stop, power readback, sensor, fan, cancellation, mapping and session checks. The production binary contains no lab workload. The normal 75 °C profile stop applies to the controller only. Stop any separately launched load before the cap expires.

### Adaptive package power

Use `sudo /usr/local/sbin/command-clocks adaptive 60` for a one-minute window. This standalone control starts at 20 W and reduces both limits to 15 W at a reported 65 °C. It returns to 20 W only after five continuous seconds at or below 59 °C. It samples the package about every 50 ms. This two-threshold approach follows Studio’s Pi pressure signal with thresholds selected for the Mac. It makes no lighting, resolution or frame-rate changes. Gaming and adaptive are separate choices. Use the steady 15 W option for the lowest tested peak. The controller does not protect a workload that continues after the profile ends.

For a lab build use `rustc --edition 2021 --cfg power_test -O clocks.rs -o check` and `c++ -std=c++20 -O2 -DPOWER_TEST pulse.cpp -o pulse -pthread -lEGL -lGLESv2` on Linux. The lab also accepts adaptive for 30 seconds. The lab guard ends its own workload at 73 °C. A synthetic four-second pulse cannot qualify a profile for sustained gaming.
