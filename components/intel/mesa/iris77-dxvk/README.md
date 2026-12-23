# Iris77 and stock HasVK on the MacBookPro11,1

The probes use standalone Wine 11.10 on Intel PCI 8086:0a2e. They leave the desktop launcher, boot image and selected graphics profile unchanged. Keep the binaries in a private scratch directory. [Physical results and limitations](RESULTS.md) cover the six original passes and two i386 passes with the timing change.

| Route | Direct3D provider | Linux Vulkan driver | Per-process options |
| --- | --- | --- | --- |
| stock | [DXVK-Sarek 1.15.0](https://github.com/pythonlover02/DXVK-Sarek/releases/tag/v1.15.0) | Installed HasVK under /opt/command-os/graphics | None |
| iris77, 64-bit | [DXVK 3.2.1](https://github.com/doitsujin/dxvk/releases/tag/v3.2.1) | [Iris77 runtime](../iris77/README.md) tree `5edae0616c3b46a5a16dfe4f5f1e8b3e44f48d95` | `HASVK_RT_PIPELINE=1 HASVK_SWEEP=1` |
| iris77, 32-bit | DXVK 3.2.1 | Same Iris77 tree, i386 build | Same feature flags, `HASVK_HSW_ARENA_MIB=256` and [optional presentation timing off](dxvk-i386.conf) |

## What each check proves

* The native preflight reads one device, a graphics queue, Vulkan version, a 256-byte push constant range, six extension names and 51 feature bits. These checks target the conventional push constant path in [DXVK device selection](https://github.com/doitsujin/dxvk/blob/v3.2.1/src/dxvk/dxvk_device_info.cpp). They do not require optional descriptor heaps. A pass only describes the advertised interface.
* In the M5 Linux guest, QEMU and Mesa's no-op Intel DRM shim returned 59 of 60 checks for each unmodified Iris77 environment. Either option alone still missed descriptorIndexing. Both together returned 60 on each ABI. The loader rejected the opposite ELF class both ways. The shim never renders. Keep these experimental options private to the candidate process. They also enable ray tracing interfaces outside this test.
* `imports.cpp` checks all three Windows module paths, resolves the entry points and compiles both Project 4 stages in Wine. `adapter.cpp` compares the D3D9 and DXGI IDs before creating a D3D11 device. On the M5 these are simulated startup tests with zero GPU frames.
* The D3D9 workload checks 32 different clear colors, reads 524,288 pixels and presents 32 times. X8R8G8B8 has an unused high byte. It does not exercise every D3D9 shader path.
* The D3D11 workload translates Project 4's `fx_dither` from `Command-Game/godot/foundation/shaders/fx_common_v1.gdshaderinc` to HLSL. It draws a triangle with a changing constant buffer, discards pixels, reads every RGBA8 texel, checks the adapter and device status, then copies to a swap chain and presents when given `present`. The verifier requires 200 presents and 13,107,200 correct pixels. The separate CPU calculation gives hash `8d907206d627ab25` for separate multiply/add or `a3c2b1aa51212b25` for a fused X term. The latter changes exactly 240 decisions. The shader comparison rejects any mismatch outside the permitted operations.
* The hardware receipts must also show the matching Unix driver, Windows DLL, Wine Vulkan bridge and active i915 memory for the renderer during a system render-busy interval. Presentation here means calls to the window system. It does not establish scanout on the internal display, an entire game, Proton compatibility, performance or conformance.

## Reproduction inputs

`TESTKIT.sha256` records the exact staged files, including the two drivers from the Iris77 build manifest. Use the official unmodified x32 and x64 releases. The upstream archive SHA-256 values are `18798917339c189a6b310f7f72a52fb85bbffc3b2c947b7934b5d271e522405c` for DXVK and `fba453585fdd1bc14ad0670278857b87b1ab2a694f29ef17e08a9f9a4cc159cc` for Sarek. The WineHQ Debian Bookworm packages are wine-devel, wine-devel-amd64 and wine-devel-i386 at 11.10~bookworm-1. The compiler was [LLVM-MinGW 20261215 UCRT](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) on the M5.

Run from this source directory with a fresh scratch directory in OUT, LLVM-MinGW on PATH and the matching Linux cross compiler, Mesa headers and Vulkan loader for each ABI. Use x86_64 and 64, then i686 and 32.

```sh
cxx="$CPU-w64-mingw32-g++"
flags="-O2 -std=c++17 -ffp-contract=off -Werror -Wall -Wextra -static -s -Wl,--no-insert-timestamp"
"$cxx" $flags -o "$OUT/d9-$BITS.exe" project4.cpp -DNINE -ld3d9 -luser32 -luuid
"$cxx" $flags -o "$OUT/d11-$BITS.exe" project4.cpp -ld3d11 -ldxgi -ld3dcompiler -luser32 -luuid
"$cxx" $flags -o "$OUT/imports$BITS.exe" imports.cpp -ld3dcompiler
"$cxx" $flags -o "$OUT/adapter$BITS.exe" adapter.cpp -ld3d9 -ldxgi -ld3d11 -luuid
"$CPU-linux-gnu-g++" -std=c++17 -D_FILE_OFFSET_BITS=64 -I"$MESA/include" -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers caps.cpp -L"$LOADER" -lvulkan -o "$OUT/caps$BITS"
clang++ -std=c++17 -O2 -ffp-contract=off reference.cpp -o "$OUT/reference"
rustc --edition=2021 -D warnings --test check.rs -o "$OUT/tests"
"$OUT/tests"
rustc --edition=2021 -O -D warnings check.rs -o "$OUT/check"
rustc --edition=2021 -D warnings --test activity.rs -o "$OUT/activity-tests"
"$OUT/activity-tests"
```

## Offline VM

Run each test pair in a separate ABI-specific Wine prefix with a virtual X display. Keep `project4.cpp` beside the imports probe and pass it as the first argument. Use the matching Mesa no-op Intel DRM library only in the adapter process and native capability probe inside the VM. Keep the simulator outside the hardware kit.

The private i386 test library had wrappers that wrote legacy stat records to time64 callers. For this VM build, omit its two appended `__stat64_time64` and `__fstat64_time64` wrappers, retaining Mesa's own stat64 and fstat64 functions and the ioctl and fcntl wrappers. Compile `sim_time.cpp` twice with `i686-linux-gnu-g++ -std=c++17 -fPIC -D_FILE_OFFSET_BITS=64 -D_TIME_BITS=$TIME -O2 -Wall -Wextra -Werror -c sim_time.cpp -o abi$TIME.o` for TIME values 32 and 64. Link both objects into the i386 no-op library. This keeps simulated character device IDs and lets glibc supply time64 records for ordinary paths.

### Mapping an i386 Wine buffer in the simulator

The old i915 no-op implementation attempted to map a whole buffer object, then added the requested offset to the result. If the full mapping failed it could still hand Wine an invalid address. The simulation needs independent mappings for each requested range because the application can release them separately. Its backing file uses 64-bit offsets on both ABIs.

Work on a private copy of the simulator source. The starting `src/intel/tools/intel_noop_drm_shim.c` for this build has SHA-256 `bd699c62a6167aa4a936a05c45abfb15a895996bf6985ddb64158ce85acb83b2`. Apply [the Iris75 simulator patch](../iris75/offline-userptr.patch) there first. Copy that translation unit to `offline_userptr.c` in scratch and confirm SHA-256 `011b8519f5bc262be78026280c325a78913689b906c75a8a4f96b9339144d4bb`. Apply `sim_mapping.patch` in scratch. Preserve the original shim's Mesa include directories, compiler defines and linkage. Build the mapped copy as the i915 object, link the additional C++ object and keep the two time-layout objects above. For example, build and test the helper on Linux with the following commands.

```sh
i686-linux-gnu-g++ -std=c++17 -O2 -Wall -Wextra -Werror -fPIC -fvisibility=hidden -D_FILE_OFFSET_BITS=64 -c sim_mapping.cpp -o "$OUT/sim_mapping.o"
for abi in i686 x86_64
do
  "$abi-linux-gnu-g++" -std=c++17 -O2 -Wall -Wextra -Werror -D_FILE_OFFSET_BITS=64 -DIRIS_SIM_TEST -static sim_mapping.cpp -o "$OUT/map-$abi"
done
qemu-i386 "$OUT/map-i686"
qemu-x86_64 "$OUT/map-x86_64"
```

The test uses a sparse temporary file. It checks range bounds, overlapping views, independent release, remapping and an offset beyond 4 GiB. Keep all simulator objects outside the hardware kit, desktop profile and Mesa delivery series. No shim changes the GPU's address width.

### Checking relocations in memory imported by Mesa

Apply `sim_word.patch` to the mapped copy of `offline_userptr.c`. The resulting SHA-256 is `8f6f2cb3f50b9f7ddcdd8606de561951537ddcae9ec58557619bd736b72aab7b`. Build the helper objects for the matching ABI. Link them with the patched i915 object and the corresponding Mesa shim dependencies. Only i386 needs the two time-layout adapters.

```sh
for abi in i686 x86_64
do
  for helper in sim_mapping sim_word
  do
    "$abi-linux-gnu-g++" -std=c++17 -O2 -Wall -Wextra -Werror -fPIC -fvisibility=hidden -D_FILE_OFFSET_BITS=64 -c "$helper.cpp" -o "$OUT/$helper-$abi.o"
  done
  "$abi-linux-gnu-g++" -std=c++17 -O2 -Wall -Wextra -Werror -DIRIS_WORD_TEST -static sim_word.cpp -o "$OUT/word-$abi"
done
qemu-i386 "$OUT/word-i686"
qemu-x86_64 "$OUT/word-x86_64"
```

The import model borrows the registered buffer for the lifetime of the test BO. Use only with the controlled in-process Wine probes. The owner must keep the indicated range valid and writable. Cold submissions write the registered relocation words. Subsequent `I915_EXEC_NO_RELOC` submissions check both those words and the presumed offsets. Ordinary objects keep their file backing. A separate run with `HSW9_TEST_STALE_WORD=1` must reject the changed sample. Discard the test prefix after a timeout and use a fresh VM for later checks.

In the x86 VM use `INTEL_DEBUG=vs,fs` for compiler output and `INTEL_SHADER_BIN_DUMP_PATH` set to a new per-probe directory to collect the native programs. Compare the actual files with `cmp` between i386 and x86-64 for each provider separately. The VM has no GPU. Preserve errors from presentation and readback, including timeouts, even if the compiler completed.

## Optional compact Wine for memory-limited tests

The 64-bit test service exhausted its 2,880 MiB limit during the first Iris77 probe. Keep this limit and the zero-swap policy. The optional `WINE8.sha256` manifest reduces the files duplicated in a temporary Wine prefix. The 34 non-Wine inputs must match the original manifest. Build the private archives on Linux from the three Wine 11.10 Debian packages pinned by `TESTKIT.sha256`. Use LLVM 19.1.7 with `llvm-objcopy` on PATH. GNU objcopy changed section permissions on the tested Wine files.

Build `wine-runtime.cpp` with a C++17 compiler. It expects a flat Windows module directory and a fresh output directory. It skips signed modules, resources without code and files without discardable debug sections. LLVM may change bytes in file-alignment padding. The packer restores that padding when the layout matches, then checks machine type, entry point, address layout, subsystem, data directories, flags and all retained section bytes. A mismatch keeps the original module. Invalid inputs and tool errors abort the build.

For each pair `amd64/x86_64` and `i386/i386`, set `deb` and `arch` respectively. Run in a fresh directory after checking all input hashes. The archive contains only the private Wine tree. The build used GNU tar, gzip and umask 002.

```sh
set -euo pipefail
umask 002
c++ -O2 -std=c++17 -Wall -Wextra -Werror "$SOURCE/wine-runtime.cpp" -o "$OUT/wine-runtime"
mkdir unpack
for f in wine-devel.deb "wine-devel-$deb.deb"; do
    ar p "$ORIGINAL/$f" data.tar.xz | tar -xJf - -C unpack
done
modules="unpack/opt/wine-devel/lib/wine/$arch-windows"
mv "$modules" full
"$OUT/wine-runtime" full "$modules"
tar -C unpack --sort=name --numeric-owner --owner=0 --group=0 --mtime=@0 \
    -cf - opt/wine-devel | gzip -n -1 > "$OUT/kit8/wine-$deb.tar.gz"
```

Place the 34 shared files in `kit8` following their manifest paths and copy `WINE8.sha256` to `kit8/kit.sums`. Use `check --wine8 EVIDENCE_DIR` to verify the compact kit, or append a physical log for the eight-case hardware check. The original route still uses `check EVIDENCE_DIR` and `kit/kit.sums`. Never mix the two manifests. Extract only the selected architecture into the private runtime directory for that ABI and remove it with the prefix at handback. Keep the original feature settings, thermal gates, CPU controls and time limits. See [the measured results](RESULTS.md) for the hardware boundary.

## 32-bit Iris77 address budget

The optional `ARENA32.sha256` kit changes only `route` from the compact Wine kit. Build the ordinary launcher without this flag to reproduce the original hash. The opt-in build limits the HasVK command arena to 256 MiB in each 32-bit Iris77 child. The device still advertises its normal heap. This choice is scoped to the two small Direct3D tests. Larger applications need an independent budget check. The stock driver, 64-bit ABI, shaders, CPU reference and Wine packages are unchanged. The launcher rejects inherited overrides.

Start with a private copy of `kit8` as `kit9`.

```sh
x86_64-linux-gnu-g++ -DIRIS77_COMPACT_X86 -O2 -Wall -Wextra -Werror -std=c++17 route.cpp -o "$OUT/kit9/route"
cp ARENA32.sha256 "$OUT/kit9/kit.sums"
(cd "$OUT/kit9" && sha256sum -c kit.sums)
"$OUT/check" --arena32 "$EVIDENCE"
```

The targeted hardware check takes a single new log after the evidence path. It requires one 32-bit Wine prefix, the two native capability checks, the arena marker in D3D11 and D3D9, and the same device, image, activity, safety and cleanup checks. Use the original modes for their full eight-case captures.

### Separate i386 presentation timing test

Wine 11.10 aborted in `vkGetSwapchainTimeDomainPropertiesEXT` during the first real 32-bit DXVK D3D11 test with the smaller arena. [DXVK enables present timing by default](https://github.com/doitsujin/dxvk/blob/v3.2.1/src/dxvk/dxvk_options.cpp#L16). Its [device selection code](https://github.com/doitsujin/dxvk/blob/v3.2.1/src/dxvk/dxvk_device_info.cpp#L580-L598) honors `dxvk.enablePresentTiming = False`. This disables the optional timing feature for the two 32-bit Iris77 programs. Both still use real swapchains and Present on hardware.

Use a separate copy of `kit9` called `kit10`. Replace only `iris77/32/dxvk.conf` with [dxvk-i386.conf](dxvk-i386.conf) and set `kit.sums` from `TIMING32.sha256`. Keep the stock Sarek configuration and both 64-bit configurations unchanged. The checker confirms the two manifests differ only at that path. Both the compact allocation and the timing switch are per-process experiments. The hardware log must show the effective option on both rendering paths. This choice has no effect on desktop-wide timing settings.

```sh
(cd "$OUT/kit10" && sha256sum -c kit.sums)
"$OUT/check" --timing32 "$EVIDENCE"
```

Append a single 32-bit hardware log to check live rendering. A targeted success applies to the two i386 DXVK cases in that log. Keep the six completed cases from the earlier compact run separately identified. A full eight-case claim for a single run requires its own eight-case capture.

## Hardware

The `window` helper uses a visible 452 × 128 Wayland toplevel. After the first frame callback it requests the [surface idle inhibitor](https://wayland.app/protocols/idle-inhibit-unstable-v1) for the duration of one ABI test. Automatic locking can be delayed while the surface is visible. The compositor decides whether to honor it. The helper does not send input, dismiss an existing screensaver, change policy or unlock the session. Closing the window cancels its child job. Keep the outer unit's 130-second limit, check for a locked seat or animation before and during the job, and stop on either.

Build this helper once on x86-64 Linux or use equivalent cross compilers and a matching sysroot. Use a scratch directory for the generated Wayland protocol bindings. These build products come from wayland-protocols.

```sh
src="$PWD"
proto="$(pkg-config --variable=pkgdatadir wayland-protocols)"
(
  cd "$OUT"
  for xml in "$proto"/stable/xdg-shell/xdg-shell.xml "$proto"/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml
  do
    name=$(basename "$xml" .xml)
    wayland-scanner client-header "$xml" "$name.h"
    wayland-scanner private-code "$xml" "$name.c"
    cc -O2 -c "$name.c" -o "$name.o"
  done
  c++ -std=c++17 -O2 -Wall -Wextra -Werror -I. "$src/window.cpp" xdg-shell.o idle-inhibit-unstable-v1.o -lwayland-client -lcairo -o kit/window
)
```

Launch `window 64 PROGRAM ...` or `window 32 PROGRAM ...` with the current user's Wayland socket and a private cache. The child must set up its own temporary XDG runtime directory. The tested parent uses a single logical CPU and a maximum utilization clamp of 320. Check the actual affinity and effective clamp in the child and again on the renderer. On HSW14, the nominal systemd CPU quota alone did not constrain utilization. The reviewed admission threshold is below 55 °C with AC and maximum fan. Stop the private unit at 76 °C or on a guard failure.

Use the existing Omarchy X11 socket bridge on an idle, unlocked seat as in [the Command OS desktop launcher](../../src/session.cpp). Mount its socket directory read-only inside a fresh private temporary filesystem. Bind only the disposable test directory back under the same path and keep its Wine prefix, home and caches there. No second compositor is required. Allow the small test windows to appear on that display. Avoid using a desktop under an active screensaver or lock.

Run `display watch MARKER 5000 COMMAND...` inside the bounded transient test unit. The child starts with `display probe MARKER` in the same namespace and environment as Wine. The probe must open the X screen and receive a real Intel 8086:0a2e DRM descriptor through DRI3 before the supervisor accepts readiness. Use a new marker under the private directory. Repeat the handshake after unpacking Wine and before starting the prefix. The separate `vm-x11` probe omits DRI3 for virtual display fixtures and cannot satisfy the hardware verifier.

The supervisor records descendant names, IDs, elapsed time, CPU ticks, interval CPU usage and cumulative render time per process. A CPU percentage of -1 means no earlier sample. Missing render counters are marked unavailable. Do not add GPU time across processes that might share a client. A startup timeout, Xwayland failure message or observed private Xwayland death terminates the supervised process group. Keep the outer service timeout and thermal stop in place for detached processes or a failed parent. The supervisor never owns or signals the existing desktop server.

Build the Linux launcher once as a 64-bit executable. It execs the requested ABI directly. Start in a new, private, user-owned kit directory on a system with the Command OS layout. Treat the manifests and the kit as separate inputs. Copy `dxvk.conf` beside the executables in each of the four route directories. It turns off adapter identity substitution for the two providers so both checks can require the actual Intel PCI identity. Verify the payload against the reviewed manifest before running any binary. The preflight and Wine steps require exclusive access to the shared Intel machine. Take the normal GPU and cooling locks and observe power, thermal and memory limits.

```sh
x86_64-linux-gnu-g++ -O2 -Wall -Wextra -Werror -std=c++17 route.cpp -o "$OUT/kit/route"
x86_64-linux-gnu-g++ -O2 -Wall -Wextra -Werror -std=c++17 display.cpp -lxcb-dri3 -lxcb -o "$OUT/kit/display"
rustc --edition=2021 -O --target x86_64-unknown-linux-musl -C linker=rust-lld -C strip=symbols -D warnings activity.rs -o "$OUT/kit/activity"
cp TESTKIT.sha256 "$OUT/kit/kit.sums"
cd "$OUT/kit"
sha256sum -c kit.sums
./route stock 32 caps
./route iris77 32 caps
```

Use an otherwise clean process environment. The stock capability screen exits 10 for unmet modern DXVK checks. Refresh a disposable Wine prefix for each ABI. Set WINEARCH to win32 or win64, WINEPREFIX to a new absolute path, WINESERVER to Wine's matching server and WINELOADER to `lib/wine/i386-unix/wine` or `lib/wine/x86_64-unix/wine` under that installation. Use Wine's private X11 display. Disable Wine desktop integration, Mono and Gecko for the test prefix. Place the unmodified corresponding DLLs beside the executables according to TESTKIT.sha256. Try each route and test in its own process.

```sh
mkdir -m 700 "$WINEPREFIX"
"$WINESERVER" -p120
WINEDLLOVERRIDES='mscoree,mshtml,winemenubuilder.exe,winedbg.exe=' "$WINELOADER" wineboot.exe -i
./route stock "$BITS" 9
./route stock "$BITS" 11
./route iris77 "$BITS" 9
./route iris77 "$BITS" 11
"$WINESERVER" -k
"$WINESERVER" -w
```

The launcher checks profile names, the prefix architecture setting, loader paths and inherited overrides. It writes one local ICD manifest per route and ABI and refuses a mismatched existing manifest. Each ABI uses the matching installed Vulkan loader from the Command OS graphics directory. Driver and Wine settings last only for the child. The optional `offscreen` argument in place of `11` is diagnostic only. A process exit code alone cannot prove the selected path.

## Interpreting interrupted hardware runs

Run `check EVIDENCE_DIR PHYSICAL_LOG` even if a guard stopped Wine. A rejected run keeps a nonzero exit status. If a case started, the checker lists all eight combinations in launch order. It distinguishes missing launches and failed exits from completed image and renderer checks. For completed cases it recomputes activity overlap only from a complete system stream and samples for the matching renderer PID. These diagnostics cannot qualify the whole run or establish an application frame rate.

## Collecting activity on HSW14

The 64-bit Linux collector monitors either ABI. Keep the observer inside the same transient test service as Wine, outside the renderer process. Use a fresh system log per ABI and a fresh client log per case. These steps require a coordinated hardware window and an independent operator-provided counter stream. The collector never launches perf or changes device settings.

1. Record `activity now` immediately before starting the separate system recording. Pipe its live CSV to `activity perf BITS ORIGIN` and redirect stdout to the system log. The recording uses a 200 ms interval, decimal point, comma separator and the events `i915/rcs0-busy/,power/energy-pkg/,power/energy-gpu/` in that order. Keep the diagnostic stream separate from Wine output. The first complete interval fixes the monotonic clock bounds. A start uncertainty of 200 ms or more invalidates the capture.
2. For each new renderer PID, run `activity observe PID ID KIT` immediately. ID has the form `stock-64-11` or `iris77-32-9`. KIT is the absolute directory seen in the renderer mappings. The observer checks the service, executable, process start tick, active ICD, D3D provider and Wine bridge. It samples i915 active memory every 12 ms. Resident memory alone cannot pass. Preserve the original clock and CPU controls, deadlines, image and mapping checks.
3. Wait for the observer to exit successfully and allow the containing interval to arrive. Run `activity check BITS PID ID SYSTEM_LOG CLIENT_LOG` before advancing to another case. Stop on any failure. Include the client's rows within its BEGIN and END markers. Include the system stream once per ABI after closing the recording normally. Require both collector and recording success. The final checker requires the exact completed interval count.
4. Keep system-wide render busy time, CPU package energy and GPU energy separate from client data. A positive observation must fit entirely inside the guaranteed part of a nonzero system render interval. Even then, the counters cannot assign an exact duration or energy cost to Wine.

The historical `hsw14-window-reviewed.txt` run lacked a per-client render counter. The following `hsw14-perf-reviewed.txt` run completed the aggregate recording but failed to parse a client field. Linux can print a bare byte count in `drm-active-<region>`. The revised reader accepts those counts and explicit B, KiB and MiB units. Zero never provides activity evidence. The full hardware check stays mandatory.
