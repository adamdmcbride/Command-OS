# Standalone Vulkan compute decoder checks

These are H.264, VP9 and AV1 **worker processes**. They do not add
Vulkan Video extensions to the selected ICD. They run separately from
the HEVC VideoCore decoder. Use an isolated process with its own device,
a parent watchdog and an explicit software ICD for the tests below.
A fence timeout or lost device leaves completion unknown. These standalone
workers report the error and exit 70 without running destructors that would
free resources or wait again on the same queue. Do not embed this fatal
error path in a player, shared driver, or long-lived server.

## Normal builds

Use the CMake inputs listed by each decoder and the SPIR-V directories
from that build. Run without storage-limit overrides. From the private
M5 ARM64 guest, the fixture root is
`/mnt/command-os/work/claude-vkvideo`. Variables h, v and a below refer
to its h264gpu, vp9gpu and av1gpu subdirectories.

```sh
timeout -k 2 100 h264/h264gpu --timing --md5 --spv "$h/spv" "$h/t/clips/bl144.264"
timeout -k 2 100 vp9/vp9gpu --timing --md5 --shaders "$v/spv" --check "$v/clips/c64.ivf.md5" "$v/clips/c64.ivf"
timeout -k 2 100 av1/av1gpu --timing --md5 --spv "$a/t/spv" "$a/t/clips/t64.ivf"
```

Require successful exit, the actual software provider and nonempty reference
files. Compare every line beginning with `frame ` in H.264 and AV1 with
`t/ref/bl144.md5` and `t/ref/t64.md5` respectively. For VP9 compare the first
field of each line with the complete vpxdec reference. Expect 30, 10 and
3 frames in command order. Exclude runtime, FPS and stage timing lines from
pixel comparisons. Preserve those lines separately for diagnosis.

## Negative controls

Use a **temporary source copy** only. Place worker_faults.hpp beside each
backend implementation and include it before the original file. Insert
`codec_test::inject(fn_);` immediately before the first device properties
declaration in h264vk.cpp and av1vk.cpp. Insert
`codec_test::inject(m.f);` immediately after `#undef LOAD` in VP9 decoder.cpp.
Require exactly one insertion per file. Rebuild the temporary binaries.
The ordinary sources never load this helper.

Run each worker as above under a separate 40 second watchdog with one
value of CODEC_TEST_FAILURE per process. Require one matching TEST_INJECT
line and no success verdict. A signal, watchdog exit or fixture rejection
(90–93) is a test failure.

| Injection | Injected VkResult | Expected H.264 / VP9 / AV1 exit |
| --- | ---: | --- |
| bind | -2 | 3 / 1 / 1 |
| map | -5 | 3 / 1 / 1 |
| timeout | 2 | 70 / 70 / 70 |
| lost | -4 | 70 / 70 / 70 |
| timestamps | 1 | 70 / 1 / 70 |

The wait callback rejects anything other than one valid fence with waitAll
and a five second deadline. Query reads must request 64-bit results without
a second wait. The test changes the result returned to the worker. It does
not hang or reset a GPU.

With the **normal** VP9 build, also require exit 1 and no PASS line on an
empty reference, a malformed digest, a one-frame reference, a doubled
reference, a wrong first digest, a zero-frame request with a reference,
and a missing shader directory. The last case exercises failed initialization
and destruction order.

## M5 evidence

Private directory `command-os/work/codec21.HxjhLmrh` under command-build.
The original ref1 and revised run3 decoded 43/43 matching frames each
with Mesa 25.0.7 lavapipe. All 15 injection and seven VP9 input checks
passed on run3. The earlier run2 comparison stopped after the reference
checks when a timing footer differed. Keep that receipt. The 89-file
workers.sha has SHA-256
`9a0bcce5f5e8fd545a3786d1efc025bf566dedf3883ad3b2237c09bb5498a0a4`.
This is software regression evidence only. Full-format coverage, V3D
execution and actual presentation speed remain separate checks.

The subsequent run5 repeated the frame and refusal checks after adding AV1
range checks, noncoherent memory error checks and staging tests. It also
passed all 47 AVGUARD cases. Its separate 63-entry run5.sha has SHA-256
`4ad5cb952210e8a048160a30efd66dd3408c0b2d3a0a66c26ae18ccca8ed95b8`.
The temporary Linux work tree was removed on exit.

## Follow-up on buffer growth and cache maintenance

On the M5, run6 repeated the 43 frame checks, 22 refusals and 54 AV1
mock checks. Its 63-entry run6.sha has SHA-256
`926c7bbc218fbc3b1182fd508784014a65e89328f28ee7cd39ae73ff72db6fcb`.

Compile tests/capacity.cpp with C++17 and assertions enabled. It checks
H.264 pool arithmetic against the shader's 32-bit word indexing and verifies
a 50% growth target capped at the aligned device limit. Of 1,226,569
synthetic size checks, 397,897 growth requests fit even though speculative
headroom would previously have exceeded the descriptor limit. This is
coverage of boundary conditions, not an estimate of how often clips hit them.

For noncoherent AV1 buffers the new path requests only the touched cache
atoms when the rounded end fits in the buffer. A one-byte change within a
64-byte atom in the test now requests 64 bytes instead of the whole
remaining allocation. Offset-only calls still cover the whole tail. No
hardware bandwidth or decode speed is inferred from the API byte counts.
