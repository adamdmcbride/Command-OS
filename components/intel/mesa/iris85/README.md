# Iris85 compressed writeback

**Both physical i686 runs passed on the Iris 5100.** This is an
opt-in extension of [Iris84](../iris84/README.md). The private volume
and paging layer change. The HasVK binaries, Khronos executables,
shaders and test list stay unchanged. No desktop default changes.

## Physical HSW14 results

On December 21 UTC the 2013 MacBook Pro ran native i686 binaries on
7.4.0-rc7-command-hsw14. The mapped driver was private HasVK
`d614c5f3ce1e`. Both stages started at 50 °C on the same boot, under
the shared lock, cooling request and effective utilization clamp of 640.
The initial preflight dismissed the unlocked user's idle animation once.
Both stages recorded five stable samples on the same desktop session.
The comparison used the official32 archive with both Amber inputs
verified against official64. No lock screen or idle policy was changed.

| Workload | Observed result |
| --- | --- |
| [24 selected Vulkan CTS cases](../iris83/matched/cases.txt) | 24 passed, zero unsupported, zero failures in 6.29 s. The timeline semaphore image test took 482,877 µs. Peak 56 °C. |
| Independent level 15, original shader | 1,073,741,824 outputs checked in 167.107 s, including setup and readback. 1,024 GPU submissions and 6,808 active i915 samples. Peak 59 °C. |
| Paging | 16 GiB input and 4 GiB output. Maximum host view 16 MiB and GPU staging peak 20 MiB. Compressed backing peaked at 122,320,576 bytes. |
| Large client memory | Peak charge 1,132,036,096 bytes in the client scope. The backing worker had a separate scope. Zero memory.high events, OOMs or thermal stops in either client. |
| Cleanup | 2,564 volume syncs and zero sync errors. Clean unmount. All 17 inventory entries verified before and after. |

The 24 cases ran without the paging layer and include a level 12 ray
query. The independent test used the original level 15 SPIR-V with
forced opaque hits and micromap lookup disabled. It checked every
result against 2 after initializing the output to a different sentinel.
This establishes bounded 32-bit execution for that workload. It gives
no additional coverage of active opacity decoding. The original i686
level 15 CTS host still overflows. Its status and the reported 1 GiB
descriptor limit remain unchanged. Full conformance is deferred.

## What failed

On the M5, a 768 MiB x86 VM booted the Command Intel 7.4.0-rc7 kernel.
The first version passed the control, then failed the first i686
synchronous unmap with ENOSYS. Adding only the data synchronization
callback reproduced the failure. Linux in this build calls
`sync_inode_metadata` in `fs/fuse/file.c` before the filesystem sync
callback. Writeback mode sends file times via `fuse_flush_times` in
`fs/fuse/dir.c`. The private FUSE volume had no timestamp callback.
This reproduces a problem with the experimental cache release policy.
The earlier physical test stopped at the desktop guard before this
policy was introduced.

[sync.patch](sync.patch) stores per-file times, supports UTIME_NOW
and UTIME_OMIT, and encodes dirty blocks of the requested file when
Linux asks for synchronization. The backing remains volatile. An
encoding error retains the dirty block, reports the failure and
prevents a clean volume exit. The serial FUSE worker owns this state.

[transfer.patch](transfer.patch) extends mapped-view cache release
to the pread and pwrite operations used by the dispatch adapter.
It calls fdatasync after writes before advising the kernel to release
those pages. Cache advice is best effort. A sync failure prevents reuse.
Active mappings are left alone. Both flags below are private to the
large client and default to off.

## Evidence

| M5 experiment | Outcome |
| --- | --- |
| 32-bit mapped views on FUSE | 96 MiB verified per arm. Cached pages fell from 24,576 to zero. Elapsed time rose from 2,457 to 3,873 ms. |
| 64-bit mapped views on FUSE | 96 MiB verified per arm. Cached pages fell from 24,576 to zero. Elapsed time rose from 2,128 to 3,275 ms. |
| Dispatch transfers on both ABIs | 64 MiB input and 16 MiB output verified. Input and output cached pages fell from 16,384 and 4,096 to zero. |
| i686 Vulkan loader, final layer and HasVK with a no-op DRM shim | 2,560 edge markers survived 1,280 windows across 16 GiB and 4 GiB buffers. 2,564 syncs, zero sync errors. |
| One-byte storage budget in a separate test VM | Mapped and direct writes both returned storage errors. Subsequent access was rejected. Volume exit 1 was required. |
| AddressSanitizer and UndefinedBehaviorSanitizer on the Linux builder | Original block tests and new timestamp, isolation, replacement, capacity and retry checks passed. |

Page counts are sampled with mincore for the tested ranges. They
exclude the compressed store and other memory. The small VM test pays
additional time for synchronous writes. Its timings do not predict the
end-to-end performance under memory pressure on the Mac. The sparse
test exercises address translation and data preservation, with no GPU
commands executed by the shim.

## Project 4 on HSW14

On December 21 UTC the same boot ran four native offscreen processes
in the order below, one per configuration. All 800 frames passed with
pixel hash `a3c2b1aa51212b25` per run. Each process checked 13,107,200
pixels and 13,107,200 fill words. Both drivers matched the prior FMA
rounding counts of zero on i686 and 240 on x86-64.

| Driver | ABI | Median µs | p95 µs | Mean sampled CPU 0 MHz | Peak °C |
| --- | --- | ---: | ---: | ---: | ---: |
| Joint V | i686 | 533.841 | 587.382 | 1947 | 47 |
| Private | i686 | 1113.784 | 1159.571 | 1975 | 48 |
| Private | x86-64 | 1124.718 | 1205.835 | 1650 | 47 |
| Joint V | x86-64 | 491.595 | 577.519 | 2151 | 44 |

The [probe](../iris67/tests/game.cpp) times queue submission through
fence completion for 180 frames after 20 warmups. It draws once,
issues two groups of 32 adjacent 4 KiB fills and copies the image.
Both profiles used optimal layouts with the disk shader cache disabled.
The private profile used an 832 MiB arena. Paging and compression were
off. These measurements do not isolate synchronization or measure game FPS.

All 572 clock samples reported 200 MHz requested and actual. The
CPU frequency varied. The same private driver reached 450–500 MHz GPU
in earlier Iris84 runs, so use the paired measurements above. Joint V
requested adjacent-fill state reuse. The private library lacks that
switch. Compare reuse disabled and enabled on identical private sources
before attributing the timing gap to it. Keep Joint V installed.

The second slot preserved session 146 without dismissing idle activity.
Each process started below 55 °C under an effective clamp of 640 with
a 15 second bound. No thermal stops, memory pressure events or OOMs
were recorded by the process guard. Both inventories verified.

## Rebuild in private scratch space

Set HERE to this directory, V to the exported HasVK headers and INCLUDE
to the Mesa include tree. Use the Iris83 build dependencies and set
the compiler for each target ABI. Keep assertions enabled.

```sh
cp "$HERE"/../iris83/{layer.cpp,blocks.hpp,volume.cpp,pool.hpp,blocks_test.cpp} .
patch -p1 < "$HERE/../iris84/drain.patch"
patch -p1 < "$HERE/sync.patch"
patch -p1 < "$HERE/transfer.patch"
flags="-std=c++17 -O2 -ffp-contract=off -D_FILE_OFFSET_BITS=64"
c++ $flags -I. -I"$V" -I"$INCLUDE" -fPIC -shared -fvisibility=hidden -Wl,-Bsymbolic -Wl,-z,defs layer.cpp -ldl -o pager.so
c++ $flags -I. -I"$V" -I"$INCLUDE" "$HERE/compressed_test.cpp" -ldl -o compressed
c++ $flags -I. -I"$V" -I"$INCLUDE" "$HERE/failure_test.cpp" -ldl -o failure
```

Build the volume and store tests once for a 64-bit Linux host.

```sh
c++ $flags -I. volume.cpp -lfuse3 -lzstd -o volume
c++ $flags -I. "$HERE/sync_test.cpp" -lfuse3 -lzstd -o sync-test
c++ $flags -I. blocks_test.cpp -lzstd -o blocks-test
./sync-test
./blocks-test
```

Run each compressed control as a regular user with a fresh private
volume and IRIS83_VOLUME set to its absolute mount path. Run the
separate failure client only in a disposable VM with a copy of
volume.cpp built with a one-byte Store budget. Never package that
fixture. Unmount and check the worker exit after each client.

Use the Iris84 client in sparse mode on a fresh volume with the
Iris83 layer settings, IRIS84_DRAIN_VIEWS=1 and IRIS85_DRAIN_IO=1.
The virtual test uses a no-op shim. Keep the shim out of hardware
packages. The 23-file hardware kit is checked after applying its
two binary deltas. The large client and the VM use identical i686
HasVK, pager, client and x86-64 volume binaries.

## Hardware and audit

After a coordinated HSW14 release, verify the new boot identity and
both locks. Preserve the existing seat, fan, thermal, clock, memory
and cancellation checks. Run the matched 24 cases first with the
official32 archive, 832 MiB arena and no paging layer. Then run
the independent 32-bit client in full mode with a 1,024 MiB arena,
both cache flags and a fresh volume. Keep the original 90 and 600
second bounds. Preserve any guard stop or failure. No automatic retry.

The original i686 CTS level 15 workload overflows before Vulkan sees
its sizes. The independent client uses 64-bit arithmetic and 16 MiB
views. It cannot establish a pass for the original test. Full
conformance is deferred.

From the private lab85 directory with lab83 and lab84 adjacent, use
the following checks. The VM audit also checks previous Project 4 controls.

```sh
shasum -a 256 -c "$HERE/RESULTS.sha256"
shasum -a 256 -c "$HERE/PHYSICAL.sha256"
rustc --edition 2021 -D warnings --test "$HERE/check.rs" -o tests
./tests
rustc --edition 2021 -D warnings "$HERE/check.rs" -o verify
./verify . --vm-only
./verify .
shasum -a 256 -c "$HERE/PROJECT4.sha256"
rustc --edition 2021 -D warnings --test "$HERE/project_check.rs" -o project-tests
./project-tests
rustc --edition 2021 -D warnings "$HERE/project_check.rs" -o project-verify
./project-verify . | diff - project-report.tsv
```
