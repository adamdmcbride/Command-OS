# Reuse a completed upload buffer

**Private ARM64 build.** See the [rebuild and paired checks](kit/README.md).
The [patch](ready.patch) is for the Studio player. The renderer must be
rebuilt against the changed driver interface. Do not apply this to Mesa.

## Behavior

Suppose two submitted workers have buffers of 16 KiB and 32 KiB. Both
have 16 KiB in use. A 24 KiB upload does not fit in either remaining
region. The original code picks the first worker, waits on its fence,
resets the offset to zero and replaces its buffer with a 32 KiB allocation.

A second search now occurs only if the original fallback is submitted,
full and too small even after resetting its offset. The search runs under
the pool mutex. It locks each alternative before checking the submitted
state, capacity and completion. Only a sufficiently large worker whose
Vulkan fence reports VK_SUCCESS qualifies. The original wait and reset
sequence still runs on the chosen worker. An unready worker is skipped.
The Vulkan method reports unexpected statuses through the engine error
path. Other backends return false by default.

The first experiment (player df44d2a5) tested capacity alone. It reproduced
9857c3f2 on reversal. **Do not run that candidate.** A reviewer identified
that it could trade allocation for a wait on a newer, incomplete upload.
The stricter patch supersedes it. The first fixture compile also stopped
on two mock collection interfaces, corrected before testing.

## Evidence and limits

| Check | Result |
| --- | --- |
| [Actual selector with synchronous C++ driver](safety1.log) | 5,879,340 independent starting states and requests per run, identical twice |
| Buffer creations | 1,962,160 → 1,923,012, down 39,148 |
| Fence calls | 3,203,994 waits per side, same submit counts per case, 78,296 extra status checks |
| Negative controls | Rejected forced ready, forced pending, wrong equal-capacity boundary, missing wait and missing unlock |
| [Exact Vulkan status method with mock API](status1.log) | Two ready, two pending and two errors classified |
| [Linux ARM64 compilation](units1.log) | Both affected translation units compiled before, after and on reversal. Original stripped objects reproduced byte for byte |

Each scenario starts from a new pool. Tests use up to four workers and
vary capacities, alignment, active spans and completion masks. They check
worker choice, unchanged neighbors, offsets, capacity, wait and reset
order, barrier callback, and lock and pool membership. They do not model
real concurrency, recurring uploads, device loss in the original wait
path or the cost of status checks under a mutex. The counts are synthetic
and give no workload frequency or FPS estimate.

The optional virtual method changes the internal driver ABI. Never link
these two objects against the previous prebuilt engine. The original
kit cannot supply the other updated consumers. A clean source build and
a mixed upload workload are required before testing on a board. Record
repeated uploads to the same workers, actual wait times, allocation
counts, render output, resets and p99. Drop the patch if checks under
the mutex cost more than the avoided growth.

## Reproduce the isolated checks

M5 directory `~/Developer/command-build/fence-choice.tprhjsNS`.
[checks.sha](checks.sha) covers 38 retained entries there. It includes
historical build records and the held first experiment. Under safe/,
[code.sha](code.sha) pins both source trees and [units.sha](units.sha)
pins the six ARM64 objects. The original player fork is bf7a302aab with
local changes. The extracted selector and worker methods also match
the clean fork at that revision. Always check the full input hashes before
applying the zero-context patch.

1. Copy the four files pinned under a/ to b/ in a private workspace.
   In b/ run `git apply --no-index --unidiff-zero ../ready.patch`.
2. In each tree extract the lines from the definition of
   `static uint32_t _get_alignment_offset(` to just before the definition
   of `void RenderingDevice::_flush_barriers_for_transfer_worker(` into
   actual.inc. Check code.sha. Put [mock.hpp](mock.hpp) and
   [replay.cpp](replay.cpp) beside a/ and b/.
3. Extract the definition of `RenderingDeviceDriverVulkan::fence_is_signaled`
   from the patched Vulkan source into method.inc next to [status.cpp](status.cpp).
   Compile both test programs separately with C++17, -O2, -Wall, -Wextra and
   -Werror. Run each. M5 run.safety1 includes the five mutation checks.
   run.units1 records the cross-compile commands.

## Independent Pi observations

[Owner receipts](owner.sha) resolve under pi-updates. The ordinary 9857c3f2
player ran with Gamescope 2ad622fe on Command OS with Adaptive Graph throughput.
These are short experiments with private Vulkan providers. None used either
upload change. The [baseline](../../LIVE.md) remains separate.

| Receipt | Change | FPS | p99 ms |
| --- | --- | ---: | ---: |
| gsfixa1, gsfixa2 | 8bb810b7 | 372.30, 365.84 | 7.717, 7.418 |
| gsfixb1, gsfixb2 | 7e4d71e8 | 373.05, 369.91 | 8.016, 7.493 |
| gsbqueue3 | B, depth 3 and requested image minimum 5 | 406.31 | 6.592 |
| gsbsplit01 | Previous settings, split CPUs and changed player priority | 416.97 | 6.625 |
| gsbwide02 | B, depth 3, requested minimum 6 and player CPUs 0–3 | 434.57 | 6.563 |

These runs changed several settings. They cannot isolate the effect of
queue depth, image count or CPU placement. Keep the held gsbthread01,
gsbwide01 and gswsiab01 attempts out of comparisons.

For the separate 87758528 diagnostic, [matrix6.patch](matrix6.patch)
applies to the original [reader](../reader.cpp) with git apply
--unidiff-zero. The ARM64 probe and earlier four-image reader are intact.
Use the new M5 reader only after operator acceptance, for example
`./matrix6 3x6 command.log`. Require exactly the expected frame depth
and reported image count. The probe reads the result of
vkGetSwapchainImagesKHR, which may differ from a requested minimum.
It accepts two or three frames and four, five or six images, with an
explicit pair argument. The [reader test](matrix6.log) matched two
archived traces, six synthetic combinations and 48 refusals. This does
not establish that any hardware run has used those six combinations.
