# Queue, fence and transfer regressions

Private development series for Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f
with the de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234
export applied. These patches have no selector, version, extension or kernel
changes. They are outside the default series. Nothing in this directory
requires a device or writes to a live Mesa tree.

## Reproduction

From this directory, with MESADIR pointing to that export before these
deltas, use a new disposable directory outside a checkout. Requires rustc,
a C++20 compiler, Git and shasum. The runner copies just the named inputs,
checks the files, applies the patches in order, runs both expected failures
and corrected cases, then reverses all changes and compares the 24 originals.

```sh
shasum -a 256 -c SHA256SUMS
work=$(mktemp -d)
rustc --edition=2021 replay.rs -o "$work/replay"
"$work/replay" "$MESADIR" "$work/run"
```

The [runner](replay.rs) extracts functions directly from each Mesa source
state. [Local results](evidence/replay.out) use simulated fences, queues and
events. The ARM64 library builds and software API runs below are separate.

## OpenGL 4.6 and OpenGL ES 3.2

Apply [wait](../relay/wait.patch), [flush](../relay/flush.patch), then
[failure](gl/failure.patch). The V3D backend now records failed server waits,
signals, flush exports and draw or compute submission errors on the context.
A failed destination stays invalid even when it previously held a valid
payload. Subsequent local waits and exports cannot report that old result.
Availability uses the timeline ioctl for binary point zero too. A successful
accumulate with no resulting descriptor is an error.

A successful submission to one engine does not imply an unrelated job on
another engine is ordered. Keep the external fence until nonblocking completion
is observed. Include it in TFU and timestamp submissions, disable asynchronous
SAND bypass while it is pending and wait before CPU clear fallback. This can
retain an FD until another submit or context destruction. An already exported
opaque handle cannot be recalled. This series does not provide cancellation
of an external process blocked inside the kernel.

The callback test checks 72 combinations, four successive snapshots, 18
publication failures, 12 wait failures, two cross-engine sequences and four
reset controls. It ran on the M3 and against the rebuilt Mesa sources on
ARM64. The M5 build reproduced d7bd5b46, built b4ce8517 twice and restored
the original twice. DT_NEEDED and SONAME stayed unchanged. The extra
Gallium import drmSyncobjTimelineWait is also an existing import in the
8bb810b7 Vulkan control. Check actual provider resolution with the selected
GL/ES loader before any activation.

## Vulkan 1.4

Apply [errors](vk/errors.patch), [carry](vk/carry.patch) and [mixed](vk/mixed.patch)
in that order. The first records device loss before Mesa's existing
lost-submit handler releases waiters. A released waiter on a lost device
does not mean useful work finished. One of the six injected failures is a
defensive zero-point check normally skipped by the common runtime.

The second preserves dependencies when an empty submission has no work
to consume its waits. The last tracks disjoint sets of engines with identical
outstanding waits. It also handles an indirect dispatch that first uses CSD
after CPU already ran. Keep all three together. The intermediate empty-submit
fix alone misses 4,088 of the mixed cases and two transitions.

| Extracted queue test | Before the relevant change | After |
| --- | ---: | ---: |
| Lost-submit cases missed | 6 | 0 |
| Empty-submit checks missed | 13 | 0 |
| Engine-mask sequences missed out of 4,096 | 4,088 | 0 |
| Indirect transitions missed | 2 | 0 |

The mixed test processes four batches per sequence. The harness models
the engine handlers and DRM calls. It does not check physical pipeline
timing or cache visibility. A queue can retain up to four snapshots until
the affected engines run or the queue closes. Exports and merges cost
additional work. Measure this separately before promotion.

The M5 replay produced e7bd8399 → a9d34d84 and, on the current Pi source
stack, 8bb810b7 → 4f3fb930. Both repeated and reversed exactly. To reproduce
the latter, first apply the [static discard fix](../vk/static-discard/discard.patch),
active-lanes.patch, grouping/schedule.patch and grouping/counter.patch
from components/mesa/pi5/perf/lanes on the current OS branch. Verify
[the pins](evidence/current.sha256). The current Vulkan dynamic symbol list,
DT_NEEDED and SONAME matched. The new Vulkan binary has not run on a Pi.

## OpenCL 3.1

The Rusticl V3D build uses the GL patches above. Follow those with
[stride](../pitch/stride.patch), [host](../pitch/extended/host.patch),
[query](../pitch/extended/query.patch), [copy](cl/copy.patch),
[destination](cl/copy2.patch), [write](cl/write.patch),
[semaphore](cl/rusticl.patch) and [profiling](cl/profile.patch).
The software build uses the Rusticl changes with llvmpipe.

The semaphore callback checks driver reset status before publishing a
payload. An error wakes waiters, invalidates the failed or skipped payloads,
sets the queue error and prevents reuse of a failed context. Reimport can
replace the failed semaphore payload. The queue itself remains failed.
Construct cancellable work only after profiling allocation succeeds. The
standalone test uses actual semaphore code with stand-ins for the driver
and queue. The event constructor has twelve additional profiling controls.

The [transfer client](cl/transfer.cpp) checks padded and tightly packed
rows, different pitches, image and sub-buffer offsets, both backing
allocations and event types. It refuses a DRM device, checks llvmpipe and
requires the expected library to be loaded. The corrected code tests row
width in bytes, converts pixel width for buffer-backed images, applies
the source base once and uses the destination's own base.

| ARM64 software case | Wrong comparisons out of 40 |
| --- | ---: |
| Prior stride, host and query fixes | 9 |
| Plus copy.patch | 5 |
| Plus destination, write and semaphore fixes | 0 |

The comparison also checks the earlier 18 transfers, 10 dimension queries,
mapped case, five events and kernel output against the prior software reference.
The first copy1 attempt lacked the patch utility. transfer2 completed the
software tests and rollback, then a quoting error stopped its report. The
corrected standalone reader checked the retained outputs. Both errors remain
recorded. The final recipe uses git apply.

The complete transfer5 rerun with profile.patch
passed the unchanged [40 checks](evidence/transfer5/fixed.out) twice and
restored the five-failure control and original library. The nine-failure
[original](evidence/transfer5/original.out) is the earlier software build
with stride, host and query patches. The [prior checks](evidence/transfer5/fixed.checks)
and kernel outputs matched on every comparison.

## Build records

[254 SHA-256 entries](evidence/standards-sync.sha) are relative to
`~/Developer/command-build/command-os/work/api1221.uIUi9FfO` on M5.
The manifest hash is f78f2dd541789093063756feaaa988bdaea0a72292d1be8d37306897d39cc7c6.
For each job, plan.NAME and NAME.task identify its isolated recipe.
The records retain the two earlier failures. Do not reuse
the old writable job paths. The proof used the command Linux guest
without /dev/dri, separate scratch and the normal shared build lock.

| Inactive M5 product | SHA-256 prefix | Test boundary |
| --- | --- | --- |
| pairguard1/private.so | b4ce8517 | Gallium compile and callback model |
| pairguard1/vulkan.so | a9d34d84 | Earlier Vulkan parent e7bd8399 only |
| current1/vulkan.so | 4f3fb930 | Vulkan parent 8bb810b7, compile and source model |
| nativeguard2/out/libRusticlOpenCL.so.1 | 9682c42d | V3D OpenCL build with profiling fix |
| transfer5/out/cpu.so | 8450987a | llvmpipe OpenCL runtime with profiling fix |

The nativeguard1 and transfer2 variants predate the profiling correction.
Each final job verified its own source reversal, namespace and scratch
cleanup. Keep the present hardware selection until independent review.

## Hardware handoff

Only the Pi coordinator may schedule a separate isolated test. Use exact
loader, driver and dependency pins, actual V3D client and engine deltas,
reset samples, cooling, memory checks and cleanup. Start with a healthy
control, then the corresponding private candidate. No intentional device
loss or forced allocation failure on hardware.

1. Exercise a binary and timeline relay with no drawing between wait and
   signal, then compute followed by unrelated binning, TFU and timestamps.
   Verify payloads and that no operation completes before its producer.
2. Check Vulkan empty and mixed-engine waits with separate producers, an
   indirect CSD after CPU, binary reuse and timeline points, then rerun
   descriptor and pipeline statistics controls. Record timings separately.
3. Use a hardware-specific OpenCL client for cross-queue signal, wait and
   reimport, profiling and the copy matrix. The software client cannot serve
   as a board client. Keep the previous profile and fallback unchanged.

Full conformance, performance and system default selection are outside this
offline result.
