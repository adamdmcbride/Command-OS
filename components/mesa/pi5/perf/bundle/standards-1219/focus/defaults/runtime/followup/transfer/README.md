# Offline TFU job cross-check

Use this optional reader with the unchanged host transfer receipt and binary
oracle. It takes the exact 49-line client stdout and a separate observer
extract from the same run. Neither input may exceed 32,768 bytes. Both use
single spaces, canonical unsigned decimal fields, and LF after every line.

## Observer extract

For each of the two held windows, independently inventory **all** aliases
of the two renderD128 DRM clients on the same verified process. Read
`drm-client-id`, `drm-engine-tfu` in ns and `v3d-jobs-tfu` in jobs from
each descriptor's fdinfo, with the V3D driver and units verified. Preserve
raw observations. Refuse missing, duplicated or ambiguous source fields.
Emit one row per descriptor, READY rows first and OBSERVE rows second.
The descriptor order within each group does not matter.

```text
EXTERNAL READY fd id tfu_ns jobs
EXTERNAL OBSERVE fd id tfu_ns jobs
```

Example with a second descriptor for the logical client, whose ID happens
to be lower than the original ID, using synthetic data only.

```text
EXTERNAL READY 4 12 9 9
EXTERNAL READY 8 23 3 3
EXTERNAL READY 10 12 9 9
EXTERNAL OBSERVE 4 12 79 19
EXTERNAL OBSERVE 8 23 3 3
EXTERNAL OBSERVE 10 12 79 19
```

Step 0 identifies the original client. Step 1 identifies the logical
client. Each uses its lowest descriptor. All 33 HOST_TFU rows must agree
on identities, principal descriptors and original time. The logical time
must never decrease and must rise by step 32. READY times must equal
steps 0 and 1. OBSERVE times must equal step 32, including original_ns.
Both external windows must contain exactly the same descriptor-to-ID
mapping. Alias counters must agree within each window. Starting counts
and times may be zero or positive. The original job count must stay
constant and the logical count must rise by exactly ten.

The expected ten jobs follow the V3D 7.1 raster transfer path in
v3dvx_meta_common.c and v3d_tfu.h. A 65,536-byte copy at zero offsets
uses 16,384 four-byte pixels, one 256 by 64 job at 1,024 bytes per row.
This check is specific to the ten-copy workload and that driver path.

## Verification on the builder

Run in a fresh scratch directory containing jobs.rs and the two saved
input files. Never stage this tool on the target.

```sh
set -eu
rustc --edition=2021 --test jobs.rs -o jobs-tests
./jobs-tests
rustc --edition=2021 -O jobs.rs -o jobs
./jobs stdout external
```

Compare the reported original and logical IDs and logical time delta
with the independent operator records and runtime/host/receipt.rs.
Use the same stdout for both readers. Require the receipt's separate
stderr, status and time-bound checks plus runtime/host/read.cpp on
words.bin. This reader cannot detect an unreported nonprincipal alias
omitted from both windows, prove process custody or attribute each
individual job to a particular copy from aggregate counts alone.

## Reproduce the recording off device

Start from the private host ICD described in [the parent build](../../README.md).
The M5 control reproduced `c3d19423d6be98477d3ed80bdafd817dfbf6e88623d6b072bd72fe9a9bb82d3f`.
In a disposable source copy, insert the contents of record.inc immediately
before the unique `v3dv_cmd_buffer_add_tfu_job(cmd_buffer, &tfu);` in
`src/broadcom/vulkan/v3dvx_meta_common.c`. The corresponding M5 trace.patch
has SHA-256 `7930d3d152220d90517ec2970897b92163652230be68ec13b357c50b75edcb7b`.
The diagnostic ICD was `b407d918d26a744ac41f83d1e7d651eb111a4b9d76fcd13d1ce72d0992f5154d`.
Keep this logging out of all operator builds.

Build transfer.cpp with C++17, -O2 -Wall -Wextra -Werror
-Wno-missing-field-initializers and -l:libvulkan.so.1. Use the private
ICD, V3D no-device shim and shader cache disabled as in tfu20a/route.
Run with one argument, target or split, and retain separate stdout,
stderr and exit status. Compare control, diagnostic twice, then reversed
control. Filter only the TFU rows from a comparison copy of diagnostic
stdout when comparing to control. Keep originals. The restored ICD
matched the initial control byte for byte. All eight stderr logs had the
same single shim diagnostic for unknown DRM_IOCTL_V3D_GET_PARAM 4096.
This is the priority query, distinct from USERPTR 256. No physical
diagnostic is exempted by this observation.

Build check.cpp with C++17 and run `./check one-target.out one-split.out`
on unfiltered recordings. The emitted fields are source and destination
handles, addresses, width, height, pitches in pixels and bytes per pixel
for each buffer. The reader checks alternating buffer identities,
disjoint ranges, both shapes and the split tail including its addresses.
