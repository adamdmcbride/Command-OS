# What the Pi graphics stack exposes

Use the exact files named in [sources](sources) relative to
https://raw.githubusercontent.com/KhronosGroup/ and verify [registry.sha](registry.sha).
The inputs are upstream OpenGL-Registry, EGL-Registry, OpenCL-Docs and
Vulkan-Headers v1.4.370. This inventory covers five C APIs. It cannot
establish all semantic requirements, shading languages, video profiles,
performance, correctness or Khronos conformance.

| Target | Core commands | Registry extension names | Vulkan feature fields |
| --- | ---: | ---: | ---: |
| OpenGL 4.6 core | 657 | 246 | |
| OpenGL ES 3.2 | 358 | 326 | |
| EGL 1.5 | 44 | 168 | |
| OpenCL 3.1 | 115 | 159 | |
| Vulkan 1.4 | 234 | 486 | 150 |

Command names are deduplicated within an API after profile removals.
Desktop extensions use the glcore token. The gl token also includes
compatibility features that do not apply to this context. Counts include
vendor, provisional and other platform entries where the registry associates
them with the API. Some entries are conditional or promoted. Unlisted names
must be triaged against the registry and device before considering a fix.
Never infer a missing mandatory function solely from an extension string.

## Rebuild off device

Use an empty output folder. Supply XML and header directories explicitly.
Use the toolchain's libxml2 include and link flags. On the Mac the include
folder is $(xcrun --show-sdk-path)/usr/include/libxml2. The reader checks
the end marker and row count, API, distinct names, and exact core feature
bit set for Vulkan. Use only complete, successfully exited captures and
verify the manifest independently.

```sh
(cd "$XML" && shasum -a 256 -c "$SOURCE/registry.sha")
c++ -std=c++17 -I"$LIBXML_INCLUDE" "$SOURCE/catalog.cpp" -lxml2 -o catalog
./catalog "$XML" features.inc >catalog.tsv
cmp features.inc "$SOURCE/features.inc"
rustc --edition 2021 --test "$SOURCE/compare.rs" -o tests && ./tests
rustc --edition 2021 "$SOURCE/compare.rs" -o compare
./compare catalog.tsv opencl "$SOURCE/evidence/cpu1.tsv" >software.tsv
```

The generated catalog carries core versions, active commands, extensions,
their command names, and Vulkan required-feature clauses. Repeated or
conditional feature clauses need individual review, including the
dependencies in the metadata column. The feature fields cover
VkPhysicalDeviceFeatures and the aggregate Vulkan 1.1 through 1.4
structures. Extension-only structures and individual limits need separate
functional tests.

## ARM64 probes

Build with C++17 and the pinned Mesa 5040b58efe include directory,
using libEGL.so.1, libOpenCL.so.1 and libvulkan.so.1 respectively.
Use the same features.inc as the inventory. Keep stdout (TSV) separate
from stderr (driver identification). The GL executable takes one of gl
or gles2. It requests the target context and records EGL client and
surfaceless display names separately. The result reader unions the two
EGL sets for the report. Check the raw scope before using any EGL name.
The CL executable checks device and versioned extension consistency,
reports individual OpenCL C features, intermediate languages and selected
properties. The Vulkan executable reports instance and device extension
names together and queries 150 boolean fields before device creation.
The registry contains each Vulkan extension's scope. No probe submits
a draw or dispatch. An application still requests its own Vulkan features
at device creation.

For each reviewed capture use one of gl, gles2, opencl or vulkan with
`compare catalog.tsv API capture.tsv`. Reported support and absence
are discovery results. The application still has to exercise each
capability. Keep outside_catalog rows for newer or profile-specific names.

Only the Pi coordinator handles the four physical captures. Require
the current normal user session, clean discovery environment without
driver selection overrides, provider paths and digests, loader and device
identity, health checks and independent cleanup. No desktop session
or system selection change is needed. Never substitute the software or
shim runs for that evidence.

## M5 results from 2026-12-21

In M5 command-os/work/api1221.uIUi9FfO, registry1 stopped for lack of a
Vulkan linker library. registry2 linked against the existing ARM64 loader.
registry3 added complete-record checks. registry4 repeats each executable
build and captures the final CL platform scope. The GL and Vulkan binaries
matched registry3 exactly. [pin.sha](evidence/pin.sha) identifies the
three final ARM64 probes in registry4/out. The CL device probe refused
llvmpipe before returning any rows. Its separate CPU_REFERENCE build
produced the included software capture twice on mixed2/out/cpu.so.

The caps1 and registry4 runs use the real driver code with a DRM test
double and explicit private paths. No Pi access, GPU commands or global
selection changes were involved. Each capture matched twice. The GL and
ES captures include EGL client and surfaceless display scope separately.
The OpenCL device and platform lists are also separate in the raw capture.
An extension listed by the platform can still be absent on the device.

| Discovery only | Pinned library | Matching registry names | Outside filtered list |
| --- | --- | ---: | ---: |
| GL | c6068867 | 165 | 84 |
| ES | c6068867 | 216 | 8 |
| EGL | 6ee60462 | 55 | 3 |
| CL | c309f765 | 61 | 0 |
| Vulkan | 8bb810b7 | 202 | 0 |

CL included 60 device names plus cl_khr_icd on the platform. Image pitch
and base alignment reported 16 and 64. Vulkan reported 24 instance and
178 device extensions. The 23 false feature bits and next tests are
[in the Vulkan review](VULKAN.md). External host memory was absent
under the shim. The previous Pi run exposed it with udmabuf available.
Do not interpret the name counts as qualification percentages.

Raw captures are under [evidence/shim](evidence/shim). Regenerate the
full comparison from these inputs with the reader above. The included
catalog digest checks the entire generated table without vendoring XML.
