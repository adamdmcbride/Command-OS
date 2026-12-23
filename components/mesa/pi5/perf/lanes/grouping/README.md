# Separating application subgroup use from the statistics counter

The previous lane-count change reduced the size of the statistics block.
The Pi still measured 7.73 and 8.11 GFLOPS in the two bounded vkpeak tests.
The disabled branch skips that block, and the driver was still grouping only
one workgroup per supergroup even with no query running.

The driver determines whether it can group work by looking for subgroup
operations in the shader. The statistics pass had already inserted its own
ballot and election. For a fixed compute workgroup containing an integral
number of 16-lane batches, run application subgroup analysis first. Then
insert the counter at shader entry, before the general subgroup lowering.
Keep the original order for variable, empty, partial or non-compute groups.
Leave the existing barrier and application subgroup rules in control.

## Reproduction on ARM64

Use Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f with the private export
de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234,
discard change 3f9aa949f83a101bc31ae4f40fbc8a561c0e8b72db783faa5d18700707981e0c
and ../active-lanes.patch a22af3d5. Apply schedule.patch last from the Mesa
root. Reverse only schedule.patch to return to the parent.

| Linux ARM64 V3DV | SHA-256 |
|---|---|
| Parent and reversal | b47f8edd3bfee477a213847635a464dd30dc085eacf3cea808eace6640b4f187 |
| Isolated candidate | 3341efa89e144840a70b29cf5071dd63370d31645d4f42e979fb3f132bc51492 |

The offline M5 folder is command-os/work/fp32.lu73WK6t under the build
root. The f1 experiment interposed control.cpp only in a guest with no
/dev/dri. It varied the benchmark's request for pipelineStatisticsQuery
(retain, omit, retain via COMMAND_OFFLINE_COUNTER) on e7bd8399 and b47f8edd.
Omitting it recovered the earlier ef92b30f instruction words for both
workloads. Do not use this diagnostic library on a device.

The late1 experiment used the original request and the V3D 7.1.10.2 noop
DRM shim. Across 72 dispatches the 4096 groups of 16 went from CFG3 0x110
to 0xf010 and back to 0x110. CFG4 remained 4096. Both scalar programs
together (881 QPU words) and both vec4 programs (290 words) matched byte
for byte across all arms. The candidate changes scheduling here. These
recordings cannot measure hardware time.

## Query controls

Build the following in a private, device-free Linux guest with matching Vulkan
headers, loader and GLSL tools. Use the pinned V3D shim and ../watch.cpp for
command recording. The separate software target expects Debian llvmpipe
25.0.7 with LLVM 19.1.7 and checks its consecutive subgroup lane ordering.
Use an isolated VK_DRIVER_FILES manifest per provider.

```sh
for op in 0 1 2; do
  glslangValidator -V --target-env vulkan1.2 -DOP=$op count.comp -o "$op.spv"
  spirv-val --target-env vulkan1.2 "$op.spv"
done
g++ -std=c++17 -O2 -Wall -Wextra -Werror query.cpp -l:libvulkan.so.1 -o record
g++ -std=c++17 -O2 -Wall -Wextra -Werror -DSOFTWARE_REFERENCE query.cpp -l:libvulkan.so.1 -o reference
```

Each path dispatches 37 groups at widths 1, 15, 16, 17, 32 and 64, first
without a query and then with a compute invocation query. The three
programs exercise an ordinary store, a subgroup ballot and a barrier.
Check 36 user dispatches per run separately from driver-internal jobs.
The expected count is 37 times the width. A fence must finish within
250 ms. The software target also checks every storage word including the
untouched tail after each dispatch.

### Expected command stream

Collect just the lines starting with BEGIN or SUBMIT from standard error
of the recording program and ../watch.cpp, one file per driver. Each of
the 18 BEGIN lines is followed by the ordinary dispatch, an internal job,
the queried dispatch and another internal job. On the shim each internal
job has one group, CFG3 0x101 and CFG4 1. The baseline uses one workgroup
per supergroup. The candidate uses 16 only for the ordinary store at
widths 16, 32 and 64, with or without the query. For all programs CFG4
is 37 times the number of 16-lane batches required by one workgroup.
A dispatch of 37 workgroups exercises a short final supergroup.

| Configuration trace | Expected SHA-256 |
|---|---|
| Parent | 200da1a315a580e6734d5801101ddd705896e570de731640156a7914abd78d81 |
| Candidate | 83dd587a1ecb21a875e99772ae8b5f06df762b5bba0bc213b2f873481814065c |

The noop shim reports one unknown DRM_IOCTL_V3D_GET_PARAM 4096 diagnostic
per run on both drivers. Keep this diagnostic with the offline receipts.
It is not an approved hardware message.

The separate Debian software run in pi-kernel-r27/csq.cM0oyiAE checked
18 available query counts and 589,824 buffer words twice with four lanes.
The recording program refused the software device. Substituting the ballot
program for the plain store triggered an output mismatch at word 1.
The software result checks the workload and the CPU expectations.
The V3D shim records submissions without executing any shader.

### Hardware review

Keep this experiment isolated. The original offline builds refuse a device node.
The Pi operator needs a separately reviewed physical client, verified driver
mappings, reset monitoring, finite waits, output guards and query readback
on hardware before any speed comparison. Confirm the device subgroup lane
mapping when selecting a ballot reference. Repeat the five descriptor cases
and alternate parent and candidate in both orders under matched clocks,
cooling and desktop conditions. Report single and dual chains separately.
A change to grouping could regress long-running programs. Leave the
currently selected driver unchanged pending those results.

On the M5, q3.root matched both expected traces twice in parent, candidate,
candidate, parent order. Each shader retained the compute statistics address
load. The three SPIR-V hashes matched the software run. The 64-entry
schedule.sha under fp32.lu73WK6t hashes to
5c254adbc7d12929c06ac50c1cad0ebcd6663baee39a2bcf5a8ec4f6b6d9fb17.
The software release.sha under csq.cM0oyiAE hashes to
41faf104c07d1f45cd39723d44bb147003888031cb4f7eae06cfceb81778de4e.

See [the separately built bounded client](BOUNDED.md) for the physical
review protocol and independent software control.

[Full-grid readback](GRID.md) covers the four fixed benchmark programs,
a finite per-index check, physical results and a separate untested-on-Pi
compiler change. For the original bounded build use revision 752c1d7249c.
