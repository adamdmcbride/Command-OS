# Bounded V3DV compute grouping comparison

This is a correctness test for the two Command drivers named in README.md.
There is no timing score. No device run or deployment is implied by the build.

## Review inputs

M5 Linux ARM64 work under pi-kernel-r27/csq.cM0oyiAE. The hw1 build
produces hw1.out/group, an AArch64 PIE of 67,648 bytes with SHA-256
71ea8f77574c238b5d58b6a31af2b26f2ae14472717f197052809574db47cee5.
It uses libvulkan.so.1, libstdc++.so.6, libgcc_s.so.1, libc.so.6 and
ld-linux-aarch64.so.1. Check the full import list including GLIBC_2.38
and GLIBCXX_3.4.29 in hw1.out/elf. Only the reader needs the transcript.
The live test has the three SPIR-V modules built in.

Build the shaders as in README.md. Check the hashes before embedding.

```text
678fd2636e75a7ae95386ed44efc06f8442d7a119d439d0f57f1a6409a59ec17  0.spv
6424337d4827709aedce34e140f0a7c9e84158f29bf00f7e26e4eca0ced7bbdc  1.spv
049a3df9fe4ad46e9396010f3db1e38dbaf0bfc7e26fddf780ccb7575c5b5fa1  2.spv
```

In a private copy on little-endian Linux ARM64 with Vulkan, libdrm and
the existing UBO observer headers, reproduce the following steps.

```sh
{
  echo 'static const std::vector<uint32_t> programs[3]={'
  for op in 0 1 2; do
    echo '{'
    od -An -tu4 -v "$op.spv" | awk '{for(i=1;i<=NF;i++)printf "%su,",$i;print ""}'
    echo '},'
  done
  echo '};'
} >programs.hpp
g++ -std=c++17 -g0 -O2 -Wall -Wextra -Werror -Iinclude \
    -I../../../vk14/regressions/uniform-buffers/readback -I/usr/include/libdrm \
    -fstack-protector-strong -D_FORTIFY_SOURCE=3 -fPIE -pie \
    -Wl,-z,relro,-z,now -pthread -s query.cpp -l:libvulkan.so.1 \
    -DGROUP_BOUNDED -o group
rustc --edition=2021 -Dwarnings --test read.rs -o test
./test
rustc --edition=2021 -Dwarnings -O -C strip=symbols read.rs -o reader
```

Add -DSOFTWARE_REFERENCE to build the separate bounded llvmpipe
reference in a guest without /dev/dri. The default builds without
GROUP_BOUNDED retain the offline tests.

## Parent responsibilities

1. Use one isolated, supervised, unprivileged process per driver. Start with
   the current b47f8edd and close the run before reviewing 3341efa8.
   Verify executable and dependency identities, the exact loader, ICD
   manifest and driver hash independently. Require a clean environment,
   no injected layers or overrides, one absolute VK_DRIVER_FILES manifest
   and no other provider. Supply the actual canonical, non-writable absolute
   path of the corresponding library as the only argument to group.
2. Apply the operator's exclusive device, idle, memory, clock, thermal,
   cooling, fault and reset controls. Impose an external 15-second wall
   deadline including startup. Capture both streams separately throughout.
   Two DRM identity lines on stdout precede the three startup lines on
   stderr. Stop on additional diagnostics or any mismatch.
3. Verify process mappings with live device/inode, path and hashes, both
   DRM identities, renderD128, and initial counters. Only then send a
   single G byte on stdin within 8 seconds of READY. Close the pipe to
   abort. The exact permitted stderr is three newline-terminated lines.

```text
device       = V3D 7.1.10.2
driver       = V3DV Mesa / Mesa 27.0.0-devel (git-5040b58efe)
READY grouping dispatches=36 queries=18 bytes=65536
```

4. Require exit zero, independent evidence of compute activity on the
   submitting client, no reset or fault, verified restoration, and
   `reader hardware stdout stderr` success. The reader checks 39 samples
   including both initial roles, one after each dispatch and one at the
   end. The program checks every alias, three reset counters per sample,
   stable physical CSD time and increasing logical CSD time across the
   test. A 250 ms fence wait cannot prevent kernel hangs.
5. For each of 36 dispatches, refill the coherent buffer with 0xa5 before
   submission. Verify all 16,384 words including the 4 KiB prefix and
   every unused word inside and beyond the 16 KiB descriptor. Each active
   query must be available with the exact 64-bit count. The ballot
   reference assumes consecutive lanes on V3D 7.1.10.2 with subgroup size
   16. Hold on any mismatch. Preserve all failures separately from timings.

## Evidence limits

Two software runs checked all 589,824 words and 18 counts each. Missing
and wrong acknowledgments were refused, as were an inappropriate driver
and the physical launch in a device-free guest. The host-side software
reference uses four lanes. Its success cannot prove V3D readback.

On the M5, command-os/work/fp32.lu73WK6t/q4.root repeated the
parent/candidate/candidate/parent command capture with the new descriptor
offset, range and host-read barrier. The 144 application dispatches
matched the original two predicted traces, and both compiler targets
reported 16 lanes. The q4.sha manifest hashes to
11f6e88a2857ce6526a4483bf2aa9ab6058bfc91e25f5b51dcb36295b63d8f6b.
The shim cannot execute the hardware-only observation path.

The final ARM64 Linux transcript reader is vr2.out/reader, SHA-256
420c598805e7263f76f09bc23934a1d1e935f5d9d9c5aadf65772d831d3a3e9c.
It rejects software results as hardware, truncated transcripts, reset
increments and inconsistent identity, sequence or activity. A separate
software-only fault injection build rejected wrong counts, unavailable
queries and changed words at indices 0, 1024, 1061 and 16383. The 24-entry
live.sha in csq.cM0oyiAE hashes to
217d46e3f2b0119e48744f91be618bec54ec1506551f4671afd260bee7a86f56.
