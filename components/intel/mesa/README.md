# Command OS on the Intel Iris 5100

Use the [public source replay](../../../builder/drivers/README.md) to reconstruct the base and the [Joint V and BS variants](iris-bs/README.md) from upstream Mesa.
The [BW experiment](iris-bw) is a separate source export on top of BS.

For the experimental Iris 5100 ray tracing and Vulkan case lists see
[iris69](iris69/README.md). [Iris70](iris70/README.md) tests the remaining
large micromap workload with bounded buffers in an isolated CTS build.
[Iris71](iris71/README.md) verifies level 13 on both unmodified test
executables and records why level 15 still fails. [Iris72](iris72/README.md)
traces the original allocation failures and checks the compiled address
calculation on both ABIs. [Iris73](iris73/README.md) adds an opt-in HasVK
compiler and binding-table path for segmented storage.
[Iris74](iris74/README.md) adds host backing and explicit, fence-protected
memory windows. The original level 13 case passes with all 16 regions.
[Iris75](iris75/README.md) adds transparent disk paging for idle host
allocations. Both Intel ABIs passed physical copy, eviction and reload
checks. The original level 15 case still exceeds the buffer and descriptor
limits. The separate [scheduled workload](iris75/grid/README.md) tests
a bounded alternative using the Iris76 B driver.
[Iris76](iris76/README.md) adds an opt-in 64-bit address translator.
The first build passed physical rollover, atomic and Project 4 checks
but regressed one ray tracing pipeline. The same case passed at 768 MiB
on the Iris 5100 on both ABIs with build B. The split-view compiler still
failed at 1,360 MiB. Disk-backed GPU copies and original levels 12 and
13 passed separately on both ABIs. B matched the previous targeted RT and
Vulkan results. Extended level 15 failed at creation of the 16 GiB input on
x86-64 before paging or shader dispatch.
[Iris77](iris77/README.md) bounds ray-query loops using both descriptor
lengths. Its separate host ran the captured level 15 shader across all
1,073,741,824 rays on both Intel ABIs. This still requires a cooperating
host that supplies smaller buffers.
[Iris77 robust](iris77-robust/README.md) is a separate export from the
same Iris76 grid tree. It uses robust buffer access to skip discarded
output stores. Choose one compiler variant per Mesa source tree.
[Iris78 through Iris82](iris82/README.md) extend the Iris77 runtime.
One private HasVK call handles page residency, descriptor windows and
GPU submissions for supported ray queries on both Intel ABIs. Ordinary
Vulkan applications still encounter the original allocation limits.
[Iris83](iris83/README.md) adds a private opt-in Vulkan layer, compressed
host backing and an active opacity validation workload. Qualification of
the original level 15 allocation remains open.
The default export remains unchanged.

Start with a Mesa repository containing Git tree
`d8ea3a6ac31f9766977b513978bcb18e35147fff` (Intel performance base
`8246fd2`, Mesa 27.0.0-devel). From the Command OS root run

```sh
rustc --edition=2021 components/intel/mesa/iris67/replay.rs -o "$TMPDIR/iris-replay"
"$TMPDIR/iris-replay" "$MESA" --export "$WORK/mesa"
```

Set `TMPDIR`, `MESA` and `WORK` to existing absolute directories. The export
destination itself must be new. Omit the last two arguments for verification
only. The verifier checks the manifests and every patch, applies and reverses
all three series using its own index and object directory, and checks the intermediate
trees. The selected Mesa repository supplies objects. Its files and index are
left in place.

| Series | Tree | Contents |
| --- | --- | --- |
| Original 39 | `bd9fcb89e06e281aa4223244a38d714fb88bb831` | HasVK v48 and shared compiler work, 19 additional GL and compute patches, two Crocus performance patches |
| [Combined 44](COMBINED.sha256) | `5aaa45bcceda5f9b612e7b0fba484ebfb65d8bb6` | Adds Iris graphics pipeline libraries, compute images, Zink, Rusticl, missing Meson inputs and recovered Iris changes |
| [Experimental 58](iris67/EXTRA.sha256) | `ea1c397de99e2d4315b78510a6d502c0a655c241` | Adds 14 follow-ups to the 44. Select with `--export-extra` |
| [Experimental 59](iris67/BYTE.sha256) | `16c21c5e1efc1dce0aa4397b0bf6713f61c3a1a3` | Adds bounded Haswell sub-dword loads on top of 58. Select with `--export-byte` |

The [Iris68 experiments](iris68/README.md) test final loop layout, shader
records and Rusticl generic address spaces. The earlier device pairing uses HasVK and Crocus GL from
`--export-extra` with Rusticl from `--export-byte`. These are per-application
packages. The separate `--export-highwater` experiment needs its own external
patch and regressed optional ray-tracing cases. See [test results](iris67/RESULTS.md).

The original Vulkan list has 18 entries. Eleven GL entries reverse-apply
exactly after that list. The Vulkan variant of the vec4 bindless sampler
header write is kept. See [GL](gl/FINAL_SERIES), [Vulkan](vulkan/FINAL_SERIES)
and [performance](perf/FINAL_SERIES) for the original decisions.

See the [Iris 5100 build and test notes](iris67/README.md) for the split
between the candidates, the per-process launchers and the hardware results.
The image boot defaults and the system ICD list are independent of this replay.
