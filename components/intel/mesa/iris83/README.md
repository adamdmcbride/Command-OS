# Iris83 experimental Vulkan paging and active micromaps

**The original x86-64 Vulkan CTS 1.4.7.1 levels 14 and 15 passed on the
Iris 5100 with a 1,024 MiB device-address arena.** This experiment used a
private paging layer and compressed host backing. It exceeds the advertised
descriptor limit and is excluded from conformance totals. The tests below
separate hardware execution, host storage and command recording. This
directory builds on the [Iris82 export](../iris82/README.md). No default,
desktop selection, global loader path, advertised property or CTS source
is changed.

## What ran

| Test on December 20, 2026 | Outcome | Boundary |
| --- | --- | --- |
| MacBookPro11,1 Iris 5100, x86-64 and i686 | 1,073,741,824 results checked per run with active opacity and 128 submissions | Uses the existing private HasVK scheduler and the captured shader's force-two-state flag. |
| M5 host spatial index | All 1,073,741,824 centroids mapped back to their own indices | CPU only. |
| M5 x86-64 and i686 under QEMU | Allocated 16 GiB and 4 GiB logical buffers and verified the last 64 KiB after remapping | Standard Vulkan calls with the layer. No graphics execution. |
| Initial physical x86-64 allocation probe | Both end checks passed. The guard returned 5 for no active GPU samples | No dispatch in this probe. The first batch stopped before the render test. |
| M5 offline command recording | The independent four-state shader passed both compiler checks on each ABI | No host import extension in the offline shim. Submission returned -7. |
| HSW13 standard Vulkan calls with active four-state map | 1,048,613 results on each ABI, two submissions, 20 MiB input and output scratch | Partial mappings into 32 GiB and 16 GiB buffers cross the 16 GiB and 4 GiB offsets. Both guards and the 37-element tail passed. |
| HSW13 Project 4 | 200 frames per ABI, image hash `a3c2b1aa51212b25` | Same driver, layer disabled for the control. |
| HSW13 original levels 12 and 13 | Both passed on both ABIs with the layer | 16 and 64 submissions. Executables and shader assembly matched Iris82. |
| HSW13 original level 14, x86-64 | Pass, 268,435,456 rays in 256 submissions | 4 GiB input, 1 GiB output and a separate 6 GiB of CPU vectors. Compressed block payload peaked at 61,141,574 bytes. |
| HSW13 original level 15, x86-64 | ResourceError from vkAllocateMemory | No virtual buffer allocation or compressed-volume I/O yet. |
| HSW14 Project 4, both ABIs | 200 frames each, same image hash `a3c2b1aa51212b25` | 1,024 MiB arena, layer disabled. |
| HSW14 original level 14, x86-64 | Pass in 60.93 s, 256 submissions | 268,435,456 rays, peak 69 °C. |
| HSW14 original level 15, x86-64 | Pass in 239.67 s, 1,024 submissions | 1,073,741,824 rays, peak 76 °C. |
| M5 setup allocation replay on both Intel ABIs | 768 MiB reproduced the failure. 832 MiB and 1,024 MiB bound all three allocations and mapped the high offsets | Allocation-only shim. No shader execution. |
| M5 adapter unit tests | Producer, wait, simulated dispatch, writeback visibility and fence order passed. Failure did not signal the fence | Test double, no GPU. Includes an ARM64 sanitizer run. |
| M5 compressed store | 44 GiB written, 48 GiB read and checked, 290,810,883 bytes peak encoded blocks | Synthetic data and generated origins. Excludes cache, page tables, compression scratch and working arrays. |
| M5 isolated 512 MiB ARM64 VM | Two 512 MiB C++ vectors, high-offset adapter unit test, clean unmount and VM shutdown | The first VM verified data but its BusyBox unmount helper failed. Both reruns used util-linux and passed. |

The two physical active runs counted 268,417,912 transparent, 268,427,339
opaque, 268,424,610 unknown-transparent and 268,471,963 unknown-opaque
input states each. GPU results were checked per ray after two-state
conversion. The M5 host decoded the same four counts. Peak package
temperatures were 77 °C on x86-64 and 84 °C on i686. Both jobs verified
the installed graphics inventories before and after execution.

The separate four-state probe sampled 263,333 transparent, 261,846
opaque, 261,489 unknown-transparent and 261,945 unknown-opaque cells per
ABI. The input classification comes from the packed map. Both unknown
states produced candidate intersections. Each shader result matched its
per-ray expected class.

## Why the first level 15 run stopped

The 768 MiB arena fits the private probe because it releases the input
before building the BLAS. The original command buffer retains the input,
map and BLAS simultaneously. The [earlier trace](../iris72/README.md)
records 268,436,480, 268,435,712 and 268,435,616 bytes. These total
805,307,808 bytes, exceeding 768 MiB by 1,440 bytes before alignment,
scratch or smaller allocations. The HasVK device-address allocator
requires 64 KiB alignment. These allocations have device addresses and
cannot use the storage-only descriptor path. The compressed store recorded
zero reads and writes for the failed case.

[arena.patch](arena.patch) adds those three overlapping lifetimes to the
independent standard probe. On the M5 the third allocation failed at 768
MiB on both ABIs. **HASVK_HSW_ARENA_MIB=1024** leaves room for other
allocations and retains the driver's single-surface code path. HSW14
replaced HSW13 between physical runs. The controlled comparison of arena
sizes was on the M5. The 832 MiB setting has only been tested offline.

The successful level 15 job used native Linux x86-64, the same executable
and private HasVK build as the failed attempt, and identical shader source
and SPIR-V assembly recorded by CTS. The 16 GiB input and 4 GiB output
passed through 20 MiB windows. This figure covers the input and output
scratch only. The monitor saw 7,015 active i915 samples and a peak
1,072,752 KiB of resident i915 buffers. Encoded backing peaked at
244,915,627 bytes. Both large cases started at 54 °C and the fan held
6,192–6,204 RPM. There were no thermal stops or retries. The private
volumes detached after each case and the installed inventory verified
before and after. The 768 MiB failure remains in the original records.

[active.patch](active.patch) activates the existing HasVK decoder on a
separate instance, removes forced opacity and checks the random map using
an independent sequential generator. Use only the full mode of this
fixture. The original sample mode assumes forced opacity. [decode.cpp](decode.cpp)
reimplements the spatial index calculation for a host-side inverse check.
[standard.patch](standard.patch) and [states.comp](states.comp) use Vulkan
calls with a different shader that reports transparent, opaque and candidate
intersections without two-state conversion. The four stored states yield
three observable classes. The original CTS case itself disables the map
at the instance, so a pass there cannot establish active decoding.

## Contract and limits

This is an **explicit Linux Vulkan layer for isolated terminal ray-query
workloads**. Only load it with the pinned HasVK ICD and test programs
whose commands have been reviewed. It has no global installation step.

* [layer.cpp](layer.cpp) supports exclusive storage-only buffers starting
  at 32 MiB with a separate coherent allocation for each buffer. It matches
  the exact outstanding requirement or a dedicated buffer on allocation.
  A small real buffer and memory token preserve Vulkan handle lifetimes.
  The working data lives in a sparse Linux file. Shared mappings and
  positional I/O handle readback, partial mapping and nonzero offsets.
* One ordinary compute dispatch must end the submission except for the
  host visibility barrier. Use one primary buffer, one set, no semaphores,
  no specialization, and bindings 0, 1 and 2 for the TLAS, 16-byte ray and
  four-byte result. Set both descriptors before recording. The layer copies
  shader words when the module is created, checks workgroup size and
  invokes the Iris82 compiler proof before submitting producers. It waits
  for those producers, executes bounded windows and signals the application
  fence after writeback. It requires the exact proven item count.
* Unrelated applications, shared suballocations, descriptor copies,
  unhandled extension entry points, indirect work and arbitrary later GPU
  consumers are outside this contract. Unsupported operations are not
  universally intercepted. Never use it as a general Vulkan layer.
  This path does not provide arbitrary GPU page faults. For applications
  outside the supported shape leave the layer off.
* Beyond RAM, [volume.cpp](volume.cpp) provides a private transient FUSE
  volume of 16 distinct 32 GiB sparse files. [blocks.hpp](blocks.hpp)
  shuffles byte columns, compresses cold 1 MiB blocks with Zstandard,
  limits encoded payload to 768 MiB and uses 32 hot blocks. Only one
  process per fresh volume. Files disappear on unmount. Incompressible
  data can exhaust the quota and mapped access may fail. Discard any
  run with a storage error or incomplete cleanup.
* [heap.cpp](heap.cpp) is a process-local alternative C++ allocator for
  contiguous allocations of 512 MiB or more. [pool.hpp](pool.hpp) rejects
  other filesystems, shared permissions and unexpected sizes. The driver
  uses a separate set of inodes. The allocator changes the host memory
  environment. An experiment with it is distinct from stock qualification.
  The 32-bit CTS calculation overflows before allocation. A partial
  mapping can serve other 32-bit programs, but cannot make a 16 GiB host
  pointer interval addressable there.
* The original request also exceeds the reported 1 GiB descriptor limit.
  The layer splits a restricted dispatch behind standard entry points.
  It leaves the advertised limit unchanged. See the [allocation audit](../iris71/README.md).
  Any extended run is an implementation experiment, excluded from
  conformance totals.

## Reproduction

Start from the exact Iris82 Mesa tree, headers and independent client
described in its README. In a private build directory set SRC to this
source directory, V to the exported HasVK directory and INCLUDE to
Mesa's include directory. Run the two patches independently on client.cpp.

```sh
patch -o active.cpp client.cpp < "$SRC/active.patch"
patch -o standard.cpp client.cpp < "$SRC/standard.patch"
patch -o arena.cpp standard.cpp < "$SRC/arena.patch"
sed -n '/^struct Origin/,/^static void mapBytes/{ /^static void mapBytes/d;p;}' client.cpp > origins.hpp
glslang -V --target-env vulkan1.2 "$SRC/states.comp" -o states.spv
flags="-std=c++17 -O2 -D_FILE_OFFSET_BITS=64 -ffp-contract=off"
c++ $flags -I"$V" -I"$INCLUDE" active.cpp -lvulkan -ldl -o active
c++ $flags -I"$INCLUDE" standard.cpp -lvulkan -o standard
c++ $flags -I"$INCLUDE" arena.cpp -lvulkan -o arena
c++ $flags -I"$V" -I"$INCLUDE" -fPIC -shared -fvisibility=hidden -Wl,-Bsymbolic -Wl,-z,defs "$SRC/layer.cpp" -ldl -o pager.so
cp "$SRC/pager.json" .
c++ $flags -I"$V" -I"$INCLUDE" "$SRC/adapter_test.cpp" -ldl -o unit
./unit
c++ $flags "$SRC/blocks_test.cpp" -lzstd -o blocks
./blocks
c++ $flags -I. "$SRC/decode.cpp" -o decode
./decode
c++ $flags -I. "$SRC/scale.cpp" -lzstd -o scale
./scale
```

Use separate builds for each ABI. Build the following only for a 64-bit
Linux host with libfuse3, Zstandard and normal user FUSE support.

```sh
c++ $flags -O3 "$SRC/volume.cpp" -lfuse3 -lzstd -o volume
c++ $flags -O3 -fPIC -shared "$SRC/heap.cpp" -pthread -o heap.so
c++ $flags "$SRC/linear.cpp" -o linear
```

Use the Iris82 environment with HASVK_HSW_GRID_LANES unset. Run the
active client with arguments full and the absolute loaded driver path
using the matching 15.spv. For the standard tests only, select
VK_LAYER_COMMAND_paged_compute in VK_INSTANCE_LAYERS and point
VK_LAYER_PATH at the matching pager.json directory and IRIS83_ICD at the
absolute loaded driver path. Use standard with argument mapping or states.
An allocation-only test has no i915 activity. Keep that observation
separate from the guarded hardware test. For the compressed experiment,
start volume with one fresh owner-only empty mount directory, check the
mount, set IRIS83_VOLUME to that path in the client only, select heap.so
as the C++ allocator for that single client and unmount after exit.
Do not set a system-wide preload or reuse the volume across clients.

The hardware order is the Project 4 regression and four-state workload,
unchanged levels 12 and 13 on both ABIs, then compressed level 14 before
the original x86-64 level 15 case. Require the shared hardware lock, AC
power, maximum fan, thermal guard, reserved available memory, bounded
cgroups, known executable hashes, one original case per QPA, measured
GPU activity and clean teardown. Keep failed runs. No full suite here.

For the 1,024 MiB trial, build a separate watchdog on the M5 Linux builder.
Leave the shared short test binary intact.

```sh
patch -s -o watch1024.cpp "$SRC/../iris67/watch.cpp" < "$SRC/monitor.patch"
patch -s watch1024.cpp < "$SRC/cooling.patch"
x86_64-linux-gnu-g++ -std=c++20 -O2 -Wall -Wextra -Werror watch1024.cpp -o watch1024
sha256sum watch1024.cpp watch1024 > monitor.sums
```

Use 210 seconds for the two Project 4 controls and level 14. Allow up to
600 seconds for level 15 after checking the private mount and file size.
The longer timeout requires a 1,024 MiB device-address arena and a 32 GiB
sparse backing file. The compressed payload cap stays at 768 MiB. Set
IRIS83_CANCEL to the lane's shared cancellation file path. Start each stage
below 55 °C. Keep the 84 °C stop, 3 GiB free space reserve, AC and fan
checks. For the large cases the client used a 70% CPU quota, 2,100 MiB
memory high and 3,072 MiB memory maximum. A separate volume process had
a 1,024 MiB memory maximum. Both scopes disabled swap. Record the kernel,
arena setting, monitor hashes, detached mount status and per-case logs
in a new giant directory. Keep the original large directory unchanged.

```sh
rustc --edition 2021 -D warnings "$SRC/check.rs" -o verify
(cd "$LAB" && shasum -a 256 -c "$SRC/RESULTS.sha256")
./verify "$LAB"
```

The private lab83 evidence sits next to lab82. The default checker requires
both the historical 768 MiB results and the two new 1,024 MiB passes.
The optional large argument requires two physical passes and therefore
fails on these historical records. Never count the offline probe as a pass
for the original workload.

Use `./verify "$LAB" giant` for the new run. The checker compares each
large case with its earlier shader assembly and executable hashes. It
also requires the Project 4 frame hashes, successful CTS records, i915
activity, complete window counts and compressed backing transfers.

## Matched comparison

[The short list](matched/cases.txt) selects 24 x86-64 cases from the
archived Vulkan CTS 1.4.7.1 runs. For stock HasVK, Joint V and the
private candidate use the same executable, list, compute and raster
workloads, CPU affinity, cold private working directories, disabled
shader cache and 90-second per-profile guard. Disable the paging layer
and C++ allocation override for all three. Level 12 is the largest
micromap in this set. Keep the separate large-buffer trial independent.

For each of `stock`, `joint` and `candidate` retain `list.txt`,
`results.qpa`, `run.log`, `exit.status` and `bin.sums` with SHA-256
of the executable followed by the mapped driver using absolute paths.
Build `matched/check.rs` with Rust 2021 and pass the parent of the three
directories. The output is a case-by-case comparison. The run must
finish with positive i915 activity and the intended library. Count
NotSupported separately. A crash or missing result invalidates the
comparison. These checks measure correctness, with no FPS score or
qualification claim.

On December 20, HSW14 on the same physical Iris 5100 produced the
following results. All three started at 54 °C. Each QPA contained all
24 results. Both experimental stacks retained the 13 stock passes.
Neither used the paging adapter or compressed volume in this comparison.

| Driver SHA-256 prefix | Passed | Unsupported | Failed | Peak | CTS wall time |
| --- | ---: | ---: | ---: | ---: | ---: |
| Stock 0013465f | 13 | 11 | 0 | 58 °C | 0.99 s |
| Installed Joint V 4fcaaa6c | 24 | 0 | 0 | 62 °C | 4.04 s |
| Experimental 039434ef, 1,024 MiB | 24 | 0 | 0 | 63 °C | 14.70 s |

Run the matched verifier against `$LAB/quick14`. The timeline semaphore
image ordering case alone took 10.793 s on the private build and 0.233 s
on Joint V. Investigate that outlier separately before making any
performance claims. Stock did less work. No change to the selected driver.
