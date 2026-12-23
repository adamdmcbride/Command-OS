# Iris 5100 Direct3D checks

## What worked on the Iris 5100

All eight targeted Direct3D checks passed across two physical runs on the Iris 5100 under HSW14. Six passed with the compact Wine kit. The last two passed after a 32-bit Iris77 configuration change. Both runs used standalone Wine 11.10 on the existing Omarchy desktop. The results cover the two small windowed programs. Proton, games, sustained speed, panel scanout and full conformance remain untested here.

The stock path uses installed HasVK and [DXVK-Sarek 1.15.0](https://github.com/pythonlover02/DXVK-Sarek/releases/tag/v1.15.0). The experimental path uses a private Iris77 driver and [DXVK 3.2.1](https://github.com/doitsujin/dxvk/releases/tag/v3.2.1). Only the 32-bit Iris77 tests used a 256 MiB command arena and the [timing compatibility profile](dxvk-i386.conf).

| Windows path | M5 virtual startup | Iris 5100 D3D11 | Iris 5100 D3D9 |
| --- | --- | --- | --- |
| Stock + Sarek, 64-bit | Passed | Passed, 81 activity samples | Passed, 10 activity samples |
| Stock + Sarek, 32-bit | Passed | Passed, 143 activity samples | Passed, 13 activity samples |
| Iris77 + DXVK, 64-bit | Passed | Passed, 88 activity samples | Passed, 12 activity samples |
| Iris77 + DXVK, 32-bit with timing option off | Passed | Passed, 130 activity samples | Passed, 14 activity samples |

Each successful D3D11 workload checked 13,107,200 pixels and presented 200 frames with the Project 4 dither shader. D3D9 checked 524,288 pixels and presented 32 frames. A sample counts a positive active-memory observation in the mapped process overlapping a nonzero system GPU interval. Sample counts cannot rank performance.

The eight passes account for 928 successful presentation calls and 54,525,952 checked pixels. All four D3D11 results matched hash `8d907206d627ab25`. The totals exclude failed attempts and M5 simulation. The original interrupted capture still fails a complete eight-case check.

## Earlier HSW14 results

The HSW14 capture in `physical-5.log` identifies Intel 8086:0a2e via DRI3 on render node 128 and the D3D11 adapter. The 64-bit process mapped the installed HasVK, Wine Vulkan bridge and Sarek D3D11 and DXGI modules. Feature level was 11.0. All 13,107,200 pixels matched the separate multiply/add reference, hash `8d907206d627ab25`. Sarek warned that custom border colors fall back to transparent black. This workload does not test arbitrary border colors or physical scanout.

The status window was shown and released. The Wine renderer stayed on CPU 0 with effective clamp 320. Temperature peaked at 67 °C from 51 °C and fan speed stayed at or above 5,825 RPM. After the activity check stopped the trial with code 46, tty1, session 1 and clock limits 1100/1100/200/100 were unchanged. The seat and cooling services were active, OOM kills stayed at zero and the temporary volume was empty. No installed files, login settings or defaults changed.

## HSW13 physical baseline

The test computer was a MacBookPro11,1 on Command OS 7.4.0-rc7-command-hsw13. All tests used a single selected ICD per process. Stock here means the installed HasVK under /opt/command-os/graphics, even when a different optional graphics launcher is available.

| ABI | Driver | Vulkan | Push constant bytes | DXVK 3.2.1 capability checks |
| --- | --- | --- | ---: | ---: |
| i686 | Stock 1cc48cdf | 1.2.363 | 128 | 46/60 |
| x86-64 | Stock 0013465f | 1.2.363 | 128 | 46/60 |
| i686 | Iris77 56ed5e07 | 1.4.371 | 256 | 60/60 |
| x86-64 | Iris77 8b173fa7 | 1.4.371 | 256 | 60/60 |

All 14 gaps were identical on both stock ABIs. They cover the Vulkan API version, push constant size, KHR load/store op none, shader integers at 8, 16 and 64 bits, 8-bit and 16-bit storage buffer access, buffer device addresses, descriptor indexing, sampled image update after bind, update unused while pending, partially bound descriptors and runtime descriptor arrays. Sarek has different requirements. The 14 misses cannot predict a Sarek result.

The first HSW13 attempt used the system Gamescope in headless mode. The second specified the stock ICD and loader. Both failed physical device enumeration inside Gamescope before Wine ran. The second attempt peaked at 68 °C, and the OOM counter was unchanged. The original seat and cooling services remained active. The private directory was removed. These are failed compositor attempts, with zero Direct3D rendering results. The matching [Command OS Intel notes](../../macbookpro11/upscale/README.md) describe the installed Gamescope capability and Vulkan loader interaction. The service and the installed executable were left alone.

## M5 virtual tests

Wine 11.10 loaded the route-local D3D9, D3D11 and DXGI modules in all four combinations in `vm8.log`. The two Project 4 shader stages compiled to 752 and 744 bytes. Both adapter APIs returned 8086:0a2e and D3D11 created a feature-level 11.0 device in each combination. The simulated device rendered zero frames.

In the earlier runs the default D3D9 behavior exposed 1002:73df and the i386 no-op DRM wrapper returned a legacy file record to a time64 caller. This produced a nonexistent Wine server path. The local DXVK configuration preserves the Intel ID. The new i386 bridge in the simulation library fixes record layout outside the hardware driver.

### How far the Windows programs reached on the M5

The M5 ran the original 32-bit and 64-bit Wine executables in a networkless x86 VM. The no-op DRM simulator can expose Mesa compilation and check relocation words. It cannot execute the generated Intel programs. The following counts compare files within each driver pair, including internal programs. They do not count rendered frames.

| Provider | D3D11 matching files | D3D9 matching files | Observed stop in the VM |
| --- | ---: | ---: | --- |
| Stock HasVK with Sarek 1.15.0 | 8/8 | 5/5 | D3D11 pixel mismatch. D3D9 surface creation failed |
| Iris77 with DXVK 3.2.1 | 6/6 | 11/11 | D3D11 pixel mismatch. D3D9 reported swapchain allocation and readback errors |

The compiler log identifies the Project 4 vertex program and both SIMD8 and SIMD16 pixel programs in each D3D11 set. Each listed file had an identical size, identifier and SHA-256 across ABIs, and the VM compared the bytes with `cmp`. D3D9 also dumps helper programs. Those files alone do not establish which stages executed. The VM-only `d3d9.deferSurfaceCreation` setting moved Sarek's error from device creation to the first Present under Xvfb. The physical kit retains its original configuration.

Two issues in the simulator accounted for distinct i386 failures.

1. DXVK attempted a 4 MiB mapping. Four configurations got the same invalid address starting at `0xffff` before the driver could compile the shaders. Mapping the requested subrange and checking the return value let the probe reach the same first pixel check as x86-64. The helper tests cover aliasing, independent unmapping, offsets above 4 GiB and six rejected inputs on each ABI.
2. Stock HasVK imported a Mesa block pool. The old relocation checker used separate zero-filled backing. Reserving 17 additional pages shifted the expected address but the sampled word remained zero. With the checker using the registered range, the same 32-bit Sarek probe verified 52 entries on a repeat submission. Flipping one bit of the sampled word in a separate negative control produced the expected device-loss error. The helper tests cover unaligned access, shared writes, guard bytes and nine rejected inputs on each ABI.

The first combined import experiment timed out before the last two arms logged any output. It remains in `vmword.log` as inconclusive. The fresh VM in `vmimport.log` ran the fixed case first and the deliberate error last. The original DXVK failure, address control, shader dumps and replays are retained separately. These fixes apply only to the test simulator. The installed Mesa drivers and Wine kit are unchanged.

The first replay with matching simulator code on both architectures, `vmsame.log`, contained an RCU stall message in two assembly records. The verifier rejects it. The repeat in `vmseparate.log` captured the probe separately and emitted kernel warnings after the test. That run reproduced all 30 binary pairs from `vmobjects.log` without the stock i386 submission error. Both widths verified the same 52-word Sarek D3D11 digest and the same 14-word and 43-word DXVK D3D9 digests. The VM logged a clocksource watchdog timeout. These runs support no timing claims.

Both C++ helper tests also completed with AddressSanitizer and UndefinedBehaviorSanitizer in the M5 Linux guest. The i386 and x86-64 checks used separately cross-compiled executables. The 17 Rust verifier tests passed, and the full hardware checker rejected the incomplete Mac log and seven simulated logs. `meter-window.log` covers only synthetic stream startup and shutdown for each ABI. No new system or client GPU readings were taken.

## HSW14 display startup

The first HSW14 attempt on the Mac used the same installed stock and private Iris77 files. Both 64-bit native checks repeated their HSW13 results. An unprivileged private Gamescope copy selected the Iris 5100. Its Xwayland child failed before Wine could start. Two Crocus warnings also occur in a successful run of a different application, so they do not establish the cause. The thermal guard stopped the unit at 84 °C and 6,196 RPM after admission at 54 °C. Temporary memory returned to zero. The early exit skipped the final seat and OOM samples. No 32-bit HSW14 Wine attempt or Direct3D frame completed in this run.

The M5 VM replayed the failure text, a silent stall, an early child exit, a disappearing Xwayland process, a stale marker, missing DRI3, a working virtual X connection and a nonzero client exit. All eight checks passed in `vmdisplay2.log`. The failure message was caught at 243 ms and the silent child loss at 782 ms from launch. The first supervisor version missed the latter on a kernel without per-thread child lists. Its replacement tracks parents through procfs.

## HSW14 direct display bridge

The second slot used the existing Omarchy X11 socket and a disposable Wine environment. The X server opened DRI3 render node 128 with PCI 8086:0a2e in 5 ms. The initial process was on CPU 0 with effective utilization clamp 320. The seat guard stopped the job during package unpacking after the screensaver returned. The peak was 56 °C. At exit the fan ran at 6,201 RPM, tty1 and the clock limits were unchanged, both services were active, the OOM counter stayed zero and the temporary volume was empty. There were no Windows frames or 32-bit starts in this slot.

In the M5 VM the socket bind and 64-bit imports worked. The combined installation timed out setting up the 32-bit prefix. The split 32-bit installation passed the same import and shader checks. The baseline VM kernel lacks HSW14's utilization clamp. Its Xvfb screen also lacks DRI3. The physical and simulated results are kept separate. The VM process tree showed Wine launching a separate Windows process via start.exe, so hardware validation must follow the actual renderer PID within its private service.

## Status window in the M5 VM

The KWin virtual compositor advertised the surface idle protocol. The helper refused a missing Wayland socket, displayed its first frame before requesting inhibition, preserved a successful child status and propagated error 17. Cancellation stopped a running child. The request was released in each of the three cases that created one. The VM verified the request lifecycle. The physical desktop makes its own decision about honoring each request.

The first combined VM launch hit the window startup alarm. Waiting for KWin readiness before opening the status window allowed the 64-bit bridge, import, shader compilation, child exit and window release to finish in order in `vmcombo2.log`. The 32-bit bridge and window were tested separately.

## Activity instrumentation after the hardware stop

The initial supervisor could print zero for a known DRM client without an engine counter. The independent raw counter field in `physical-5.log` was empty. Treat its render duration as unknown. The original kit manifest is preserved as `kit5.sums`.

The revised Linux x86-64 supervisor passed seven counter fixtures on the M5. They cover an empty directory, a missing field, a genuine zero, a duplicated client, two different clients, wrong units and a negative duration. The production binary also stopped on missing X11. The first link attempt lacked the Xau and Xdmcp runtime libraries in the cross sysroot. The successful build resolved them from the offline Debian packages at link time.

The updated Rust collector requires positive i915 active memory in the identified Wine process and a simultaneous nonzero render-busy interval from the system. GPU busy time and package and GPU energy cover the entire system. They cannot measure the cost of one Wine process. The M5 ran the x86-64 collector on a synthetic counter stream. A busy guest exceeded 200 ms start uncertainty and the collector refused it. A separate run with the binaries on the guest disk matched a client before the stream closed and rejected an incorrect PID, wrong ABI and incomplete interval.

Replaying eight earlier HSW14 compute captures with their nominal 200 ms offset found overlaps for 1,299 of 1,307 positive client samples across 304 system intervals. These were compute parser checks only. The earlier Wine capture lacks the necessary fields for a retrospective match. All eight Wine cases still require live activity checks in a coordinated hardware window.

### HSW14 on 21 December UTC

The second physical run in `physical-6.log` used `kit6.sums` and the revised supervisor. Both 64-bit native probes reproduced the expected capability counts. The 64-bit stock Sarek probe again passed 200 presents and 13,107,200 pixel checks with hash `8d907206d627ab25`. The system recorder completed 157 intervals, but the mapped renderer's reader returned `invalid fdinfo`. No client samples survived. The run stopped with code 46 before D3D9 or either Iris77 Windows workload. The temperature rose from 50 to 54 °C, the fan stayed at or above 6,063 RPM and the CPU 0 clamp was 320. Session 146 on tty1, clock limits and the OOM count were unchanged at cleanup.

The 7.4-rc7 kernel's `drm_fdinfo_print_size` emits a bare byte count for zero and values that are not multiples of 1 KiB. The old reader required a unit on every value. The exact rejected line was not recorded on the Mac. Compiling that kernel function in a standalone fixture on the M5 reproduced the error on four of seven examples. The new collector passed all seven and treats zero as an idle sample. It still rejects malformed fields and requires active memory during a system render interval. See `fmt7/m5.log` for the old failure, corrected run and negative controls. Only the collector changed in the 37-file kit.

### First verified client activity and memory stop

In `physical-7.log` the 64-bit stock Sarek D3D11 test returned 200 presents and 13,107,200 correct pixels, hash `8d907206d627ab25`. D3D9 returned 32 presents and 524,288 correct pixels. The mapped clients supplied 62 and 15 positive samples respectively during nonzero system render intervals. The system recorder completed 167 intervals. These counts cannot assign total GPU time or energy to a process.

The Iris77 D3D11 process started. Before its first verified image, the service reached its 2,880 MiB cap and the kernel killed Wine's explorer.exe. The matching cgroup record in `wine8/cgroup.log` reports 2,925,871,104 shared-memory bytes. The file count includes those same bytes. This evidence does not isolate the allocation to DXVK, the driver or Wine. The guard stopped the trial at the first failure. The temperature peaked at 56 °C from 48 °C, fan speed stayed at or above 5,900 RPM and the CPU 0 clamp was 320. The status window closed. Session 146, tty1, clock limits, seat and cooling survived the isolated failure. The temporary files were removed. The higher OOM count disqualifies the run as a complete matrix.

### Compact Wine on the M5

The original 37-file kit remains pinned by `TESTKIT.sha256`. The optional 36-file kit replaces only three Wine packages with two architecture-specific archives. Both archives reproduced byte for byte from Wine 11.10 inputs. The M5 replay used the same Project 4 tests, Sarek, DXVK and Mesa binaries.

| Windows process | Modules reduced / total | Original prefix | Compact prefix | Compact runtime and prefix |
| --- | --- | --- | --- | --- |
| 32-bit | 821 / 1,099 | 721 MiB | 282 MiB | 680,308,736 bytes |
| 64-bit | 761 / 1,038 | 888 MiB | 296 MiB | 714,375,168 bytes |

These are allocated filesystem blocks on the VM volume, rounded up for the prefix columns. The 60 compiled objects matched the previous captures and formed 30 byte-identical pairs across ABIs. The no-op driver still fails the pixel or presentation check in each case. There are zero verified GPU frames from the VM.

The second VM experiment extracted each pinned archive to tmpfs and created a fresh prefix under a 2,880 MiB memory limit per architecture. Both runs reported zero memory-limit hits, OOM events or kills. In `wine8/cap.log`, the 32-bit DXVK D3D9 client lost the X connection after compilation. It never proved the two relocation checks. It remains an incomplete result. In `wine8/cap2.log`, the same workload with additional display logging retained a live Xvfb server after all eight probes and completed both relocation checks. This does not establish the cause of the first interruption.

| VM cgroup | First peak | Repeat peak | Limit |
| --- | ---: | ---: | ---: |
| 32-bit | 1,447,026,688 B | 1,445,793,792 B | 3,019,898,880 B |
| 64-bit | 1,124,753,408 B | 1,124,667,392 B | 3,019,898,880 B |

The VM ran 32-bit first for cross-architecture binary comparison. Shared cache charges can depend on launch order. The Mac's real i915 allocations and window system are absent in this measurement.

The updated Rust verifier passed 20 tests and the collector passed seven. Both Wine module comparisons rejected all seven in-memory changes to retained content or metadata on the M5. The full hardware verifier rejected three partial physical logs and four VM logs. The compact verifier also rejected the old transfer manifest. See `wine8/check.log`, `wine8/pe.log` and `wine8/reject-wrong-kit.log`.

## Compact Wine on the physical Mac

The `physical-8.log` run used the 36 inputs in `WINE8.sha256` on HSW14. It passed all four 64-bit checks and both stock 32-bit checks. All three D3D11 readbacks matched hash `8d907206d627ab25`. Both Wine services held the same 2,880 MiB limit, and the user-slice OOM count stayed at 1. The 64-bit service peaked at 67 °C with minimum fan speed 6,058 RPM. The 32-bit service peaked at 60 °C with a 6,195 RPM minimum. The mapped 32-bit Iris77 process selected feature level 11.0 but exited with code 3 before returning a verified image. The supervisor stopped before D3D9. The original verifier rejects the capture as incomplete.

The successful 64-bit DXVK logs included a display metadata warning. The missing EDID prevents drawing conclusions about color management. These are small windowed workloads on the existing X11 bridge. The 64-bit Wine prefix also recorded a missing 32-bit helper during startup. The 32-bit Wine tests used a separate prefix.

### Isolating the 32-bit failure

In `physical-9.log` the only package change was the opt-in launcher. A 256 MiB arena reduced the i915 active-memory observation for the affected client from 1,574,284 KiB to 263,564 KiB. These are individual observations, not process peak measurements. The 32-bit D3D11 program still exited 3. The additional diagnostic output captured a Wine assertion in `vkGetSwapchainTimeDomainPropertiesEXT` after swapchain creation. There was no new OOM event. The clock settings, desktop session, cooling and seat were preserved at handback.

The M5 rebuilt the unmodified launcher byte for byte. The new launcher selected 256 MiB only on 32-bit Iris77. Both VM replays verified all 30 shader pairs, imported-buffer checks, Xvfb liveness and zero OOMs. Changing the arena changed the expected address-dependent relocation digests only in the i386 Iris77 case. The next kit differed only in `iris77/32/dxvk.conf`. DXVK logged the timing option as disabled on D3D11 and D3D9 there. The other three paths kept their original settings. The VM cannot establish success of the physical presentation call.

### Successful 32-bit Iris77 run

The 256 MiB arena alone still produced the Wine assertion. In `physical-10.log` the only change from the failed `ARENA32.sha256` package was `dxvk.enablePresentTiming = False` in the local 32-bit Iris77 configuration. Both programs logged the option. Both created swapchains and returned correct pixels. The driver, DLLs, Wine, launcher, workloads and reference images were unchanged. This works around the failed timing query. The cause inside Wine and support for the optional timing extension remain open.

The two cases ran in one new service on the same HSW14 boot and desktop session. Entry was 53 °C. The peak was 67 °C and fan speed stayed at or above 5,910 RPM during the service. The OOM kill count stayed at 1, clock limits remained 1100/1100/200/100 and the temporary window and files were removed. No login, driver selection or desktop settings changed.

The 32-bit run also logged a missing monitor EDID, fallback display metadata and Wine prefix setup errors involving OLE and `winemenubuilder.exe`. Both programs completed their checks in spite of those messages. This does not verify desktop integration, monitor color handling or HDR.

| Archive | Manifest SHA-256 prefix | Physical result |
| --- | --- | --- |
| `physical-8.log` | `6ae21e831851` | Six passed, i386 Iris77 D3D11 exited 3 and D3D9 did not start |
| `physical-9.log` | `1fde0d5aa045` | i386 Iris77 D3D11 exited 3 with the smaller arena, D3D9 did not start |
| `physical-10.log` | `c99b49a8bc6b` | Both i386 Iris77 programs passed with optional timing off |

The final Rust checks passed 23 verifier tests and seven collector tests. All 18 negative checks were rejected, including an M5 simulated capture, incomplete or mismatched physical logs, and 13 modified copies of the passing log. These include a wrong driver or loader, inconsistent timing, a wrong provider version, missing per-client activity, bad pixels, changed CPU and thermal limits, a new OOM kill and a missing handback. The original logs remain unchanged. See `wine10/check.log`.

## Rechecking local evidence

The evidence directory on the control Mac is `command-mbp/hardware/iris16/iris67/lab77/dxvk` under the private Intel experiment archive. From this source directory, compile the checker as described in README. Use the raw files from a single captured kit.

```sh
(cd "$EVIDENCE" && shasum -a 256 -c "$SOURCE/EVIDENCE.sha256")
"$OUT/check" "$EVIDENCE"
"$OUT/check" --wine8 "$EVIDENCE"
"$OUT/check" --arena32 "$EVIDENCE"
"$OUT/check" --timing32 "$EVIDENCE"
"$OUT/check" --timing32 "$EVIDENCE" "$EVIDENCE/physical-10.log"
```

The default check verifies the original kit. The flags select compact Wine, the 32-bit command arena and the timing compatibility profile respectively. Each verifies offline controls, VM evidence and each of the three historical captures above, including both failures. It checks the exact loader and both Wine Vulkan modules, the selected HasVK and each Direct3D DLL. The archived activity counts come from fresh comparisons of client timestamps with system render intervals. To check a physical run, append its raw log path. Default and compact modes require a complete eight-case run. The other two modes require one 32-bit DXVK service with two rendering cases. The verifier checks the selected manifest, display bridge, process mappings, activity overlap, readback, presentation and clean handback. Full conformance is deferred.
