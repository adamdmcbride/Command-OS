# Iris75 disk paging for Linux HasVK

Iris75 lets Mesa release the physical pages of an idle, disk-backed host
allocation without changing its virtual address. The driver uses this
path only when explicitly enabled. Build B passed GPU copy and reload
checks on the physical Iris 5100 under x86-64 and i686. The installed
driver, default series and Vulkan CTS are unchanged.

## What the driver does

The [paging patch](paging.patch) follows [Iris74](../iris74/README.md).
Set `HASVK_HSW_HOST_BACKING=1` and `HASVK_HSW_PAGE_DIR` to an absolute
path on a disk filesystem supporting unnamed temporary files. Use a private
directory owned by the calling user with mode 0700. The driver rejects a
final symlink, tmpfs and ramfs. With no directory, the existing memfd
path remains active. Without host backing, ordinary allocations use the
existing driver.

The existing Haswell eligibility checks still apply. They select ordinary
host-visible coherent allocations from 64 MiB through the 1 GiB device
buffer limit. External memory, WSI, dedicated images and device-address
allocations stay on their original paths. Each file is unnamed and
preallocated before the driver publishes the shared mapping. The allocation
must fit the process file-size limit. A free-space check leaves a 3 GiB
reserve at the time of the check. Concurrent writers can change free space.
An invalid directory or failed reservation rejects an eligible allocation.

* A successful submission marks matching buffer objects as used. The
  driver checks the validation-list index and the buffer identity. It
  considers other pending objects for retirement.
* Unmapping host memory triggers a retirement attempt. A successful
  `vkQueueWaitIdle` retries after the Vulkan runtime drains the queue.
  The device mutex protects publication, host access and submission.
  Each candidate must be unmapped by the application and pass a zero-time
  GEM wait. A busy object or failed wait remains pending.
* Retirement synchronizes the shared mapping, discards process page
  table entries with [MADV_DONTNEED](https://man7.org/linux/man-pages/man2/madvise.2.html)
  and advises the kernel to drop clean file pages. Subsequent accesses
  reload data at the same virtual addresses. An error keeps the allocation
  pending. No hole punching or address reuse occurs during retirement.

The kernel decides how many pages it can reclaim. Writeback is synchronous
while the device mutex is held, so latency on the Mac needs measurement.
A persistently mapped allocation stays outside explicit eviction until
unmap. A whole GEM object still has to fit the GPU address space. This
change does not split arbitrary dispatches, implement GPU fault replay or
raise any Vulkan limit.

## Why the original level 15 still stops

The [unchanged case](../iris69/tests/sweep-skips.txt) in
[VK-GL-CTS 1.4.7.1](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1176)
creates a 16 GiB origins buffer and a 4 GiB results buffer with whole
storage bindings. The previous hardware trace rejected the first
`vkCreateBuffer` with `VK_ERROR_OUT_OF_DEVICE_MEMORY`. The driver never
reached memory allocation or dispatch. The ordinary profile reports
`NotSupported` at the subdivision check. See [Iris71](../iris71/README.md)
for the additional CPU vectors and the i686 size overflow.

Both offline Iris75 builds report 1 GiB per buffer, 1 GiB per storage
range and 2 GiB per allocation. Neither advertises
`VK_EXT_shader_64bit_indexing`. The [buffer rule](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferCreateInfo.html)
and the [whole descriptor rule](https://docs.vulkan.org/refpages/latest/refpages/source/VkWriteDescriptorSet.html)
are independent. Without the indexing feature the effective descriptor
range must fit [a 32-bit limit](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceLimits.html).
Even the 4 GiB output exceeds the largest unsigned 32-bit value by one
byte. A conforming route needs a legal indexing path for the application's
actual device and pipeline creation, a large virtual allocation with
bounded GPU residency and sufficient space for the application's host
data. Segmented shader arithmetic and host paging alone cannot supply
those requirements. Neither a larger advertised limit nor a substitute
tiled run counts as passing the original case.

## M5 results

The exported Mesa 27.0.0-devel tree is
`b24005586e10fa1635f7170a7f966531b36249fc`. All 70 patches applied and
reversed. The six modified files in the Linux build matched the independent
export. The default 59-patch replay also passed.

| Check | Result | Scope |
| --- | --- | --- |
| [Pager](pager.cpp) | 50,331,648 comparisons per run, 16,384 pages resident before eviction and zero after the last measured eviction | Native Linux arm64 and QEMU x86-64 and i686. Real file IO with simulated busy and failed writeback paths |
| [Wide mappings](wide.cpp) | 16 GiB and 4 GiB reserved separately, sampled 8 MiB and 2 MiB through the last word | Native arm64 and emulated x86-64. i686 rejected both sizes. No GPU buffers |
| [Vulkan mapping](memory.cpp) | 64 MiB and 1 GiB each passed three unmaps and reload checks on both Intel ABIs | HasVK with simulated DRM, including memfd, default and invalid-directory controls |
| Deferred idle check | Build A missed the final retry. Build B retired the object after a simulated busy poll on each ABI | Mapped host memory remained protected |
| Project 4 | Graphics pipeline creation passed on both ABIs | Checked the dither shader against the Command game source. No draws |
| Levels 13, 14 and 15 | All six complete SIMD8 listings matched the prior physical Iris74 compiler output | No shader dispatch |
| [Host import](transfer.cpp) | Three 32 MiB copies through one imported address, six page-outs, three fence checks, 50,331,648 words verified | CPU Vulkan reference using llvmpipe on the M5 Linux guest |
| GPU copy negative control | Both no-op devices failed the first copy readback as expected | Simulator only, with no GPU readback |
| Physical Iris75 B | Two 32 MiB GPU copies, six page-outs and five host mappings per ABI | 50,331,648 copy words and 25,165,824 mapped words checked per ABI. No compute dispatch |

The guarded x86-64 and i686 probes peaked at 63 and 68 degrees C,
respectively. Both recorded active i915 buffers and reached the
expected writeback sequence. The 17 installed file digests matched
before and after the run. The separate [grid scheduler](grid/README.md)
uses the subsequent Iris76 B software address translator.

The unmodified offline DRM shim returned a negative error code without
setting errno for the zero-sized userptr probe. This silently skipped host
backing even with a bad directory. [The separate simulator patch](offline-userptr.patch)
models the actual ioctl error convention, fixes pointer casts and can
defer a nonblocking poll after submission with `INTEL_STUB_DEFER_POLL=1`.
It applies only to the offline shim. It is excluded from the HasVK export,
the CTS binaries and the hardware kit. The corrected invalid-directory
control must fail at `vkAllocateMemory` before any host mapping.

## Reproduction

Use the Mesa source pin from the [parent README](../README.md). Run from
the Command OS root with a fresh work directory and the private lab75
evidence alongside the lab72 and lab74 captures.

```sh
p=components/intel/mesa
rustc --edition=2021 -D warnings "$p/iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris75-paging "$WORK/mesa75"
rustc --edition=2021 -D warnings --test "$p/iris75/check.rs" -o "$WORK/tests"
"$WORK/tests"
rustc --edition=2021 -D warnings -O "$p/iris75/check.rs" -o "$WORK/check"
"$WORK/check" "$LAB75"
(cd "$LAB75" && shasum -a 256 -c "$OLDPWD/$p/iris75/RESULTS.sha256")
```

Build the C++ probes on Linux with C++17, `-D_FILE_OFFSET_BITS=64`,
and include directories `include` and `src/intel/vulkan_hasvk` from the
export. Link the Vulkan loader for transfer and memory. Give pager, wide
and transfer their own empty mode 0700 disk directories. Wide briefly
preallocates up to 16 GiB and requires more than 5 GiB to remain free.
Transfer requires a CPU Vulkan implementation supporting external host
memory. Use the [Iris72 pipeline probe](../iris72/pipeline.cpp) with
the saved three SPIR-V modules and `INTEL_DEBUG=cs` to compare assembly.

For the physical test use the private candidate only under the shared
Iris hardware lock and the existing guarded cooling service. Verify both
driver hashes and the installed baseline. With host backing and the private
page directory enabled, run `memory64 vert.spv frag.spv 64 gpu` and the
equivalent i686 binary. The probe rewrites the destination between copies,
checks all words while mapped and reads them again after eviction. Use
`check LAB75 --copies` on the two guarded logs in `b/copy-{64,32}`.
The `queue` argument is reserved for the offline simulator. Preserve
the unchanged level 12 and 13 baseline, the original level 15 result
and the rendering checks separately. Avoid attempting the oversized i686
case. Do not promote this experimental export on offline evidence.
