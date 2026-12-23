# Preserve the Pi OpenCL ABI while adding the 3.1 core call

The archived Arm64 Pi loader exposes 133 versioned functions. Its Rusticl
platform returned a valid clGetKernelSuggestedLocalWorkSizeKHR through
extension lookup. A program linked directly to the OpenCL 3.1 core function
could not start. That failure occurs before the program can query Rusticl.

The original [fleet25 loader](../defaultpack22/README.md) adds the new
core function but hides ten functions supplied by the older loader. Those
dispatch functions already exist in the upstream source. The
[linker map change](exports.patch) makes them public at the exact symbol
versions in [the archived inventory](stock.abi). The change adds no device
feature bits. In particular, a visible EGL sharing function does not establish
that this device can share a specific image.

## M5 ARM64 Linux results

Each comparison used the same isolated V3D DRM shim, Rusticl 30c50fa2
and a fresh process. All application launches used empty environment
settings for loader and vendor selection. No kernel was submitted.

| Loader | Application linked to old loader | Core 3.1 program | Platform KHR query |
| --- | --- | --- | --- |
| Archived 146ae024 | Passed | Exit 1, missing OPENCL_3.1 | Passed |
| Original candidate e9cefebc | Exit 127, missing clGetKernelSubGroupInfoKHR | Passed | Passed |
| Revised 259c7abe | All 133 names and versions, ten linked imports passed | Passed | Passed |

[Seven selections](results/compat/status) include a repeat, reversals
and restoration of the old loader. [Binary hashes](results/compat/binaries)
match on both rebuilds of the revised loader. The old and new lookup
paths agree on 128, 128×2 and 128×2×1. The newer core call and the
platform alias rejected invalid dimension and output arguments. The
[ten negative tests](invalid.cpp) also check error handling at the
restored entry points. Successful device operations through all ten
extensions remain unverified.

The integrated replay verified the exact fleet25 archive by streaming
a regenerated archive through a byte comparison. It switched graphics
and compute in a disposable root and bound only the loader file read-only
over the archived target inside the private mount namespace. Two passes
retained the existing graphics results. Across the run, 109 positive
checks and 12 expected selection refusals passed. The controls without
the new loader consistently lacked the core entry. The final unmount
returned the original inode and bytes. Vendor and graphics selection
rolled back with the new trees hidden. The loader cache remained intact.

| API | Resolved in each [joined pass](results/joined/integrated1.lookup) |
| --- | ---: |
| OpenGL 4.6 | 657/657 |
| OpenGL ES 3.2 | 358/358 |
| EGL 1.5 | 44/44 |
| Vulkan 1.4 | 234/234 |
| OpenCL 3.1 | 115/115 |

These are symbol counts. The guest has no GPU and the Vulkan host-import
prerequisite was absent. Full conformance and default activation remain open.
The first joined attempt exhausted its temporary RAM filesystem while
duplicating the archive. Streaming the comparison fixed this. A later
invalid-argument fixture failed to compile with a misspelled enum. The final
run used CL_KERNEL_SUB_GROUP_COUNT_FOR_NDRANGE_KHR. Both failed attempts
released their isolated mounts. The guest returned to Stopped after each job.

## Rebuild

Use Khronos OpenCL-ICD-Loader 0681b9e7c4dca4ce378cf09dbf299de28ff545ac
with the [pinned headers](../defaultpack22/driver/headers.sha). The source
archive in the original release has SHA-256
a218ab81105882cf5364df17126a129a5767101ed70db3814d6509575f855625.
Preserve the upstream license. Use fresh build directories for a replay.
Set T to this directory, H to the OpenCL-Headers root, S to the loader
source, OLD to a private directory with the archived libOpenCL.so.1 and
OUT to an empty build directory.

```sh
(cd "$H" && sha256sum -c "$T/../defaultpack22/driver/headers.sha")
git -C "$S" apply "$T/exports.patch"
(cd "$S" && echo "45bf13d8f2f12276815bd95cc2fc36f1f7d30d3183748d64c94a7fa84fdd3232  loader/linux/icd_exports.map" | sha256sum -c -)
cmake -G Ninja -S "$S" -B "$OUT" -DCMAKE_BUILD_TYPE=Release \
  -DOPENCL_ICD_LOADER_HEADERS_DIR="$H" -DENABLE_OPENCL_LAYERINFO=OFF
ninja -C "$OUT" OpenCL
cd "$OUT"
flags="-O2 -std=c++17 -Wall -Wextra -Werror"
for name in legacy invalid
do
  g++ $flags -Wno-deprecated-declarations -I"$H" "$T/$name.cpp" \
    -L"$OLD" -Wl,-z,now -l:libOpenCL.so.1 -ldl -o "$name"
done
g++ $flags -I"$H" "$T/direct.cpp" -L. -l:libOpenCL.so.1 -ldl -o direct
g++ $flags -I"$H" -DOFFLINE_ONLY "$T/client.cpp" -ldl -o offline
g++ $flags -I"$H" -DPHYSICAL_ONLY "$T/client.cpp" -ldl -o check
```

For isolated replay provide /stock.abi and the archived loader at
/usr/lib/libOpenCL.so.1.0.0 with its usual SONAME link. Keep the
[provider files](../defaultpack22/driver/compute-new.sha256) fixed and
use the fleet25 shim. Run legacy and direct separately for every loader.
Run invalid only on the corrected loader. Compare the linked clients and
the independent offline lookup client against [recorded statuses](results/compat/status).
The offline lookup takes the absolute path and installed or private.
Stock exit 3 records a real missing core function.

## Operator review

The [isolated payload manifest](stage.sha) pins check, libOpenCL.so.1
and loader.LICENSE separately from the [bundle](results/joined/bundle.sha).
No installation is included. Recheck the current loader digest on target.
Use the existing supervised operator protocol and two separate processes.
The physical check accepts only the following exact argument pairs.

```text
/usr/lib/libOpenCL.so.1.0.0 installed
/run/command-cl31/libOpenCL.so.1 private
```

Use an ordinary UID/GID 1000, the render node, no overrides, and a parent
input pipe. Inspect the loader and provider mappings and hashes before
sending one G within 15 seconds of READY. The private path must identify
the candidate inode, including when it is also bound in an isolated view.
The physical build refused the guest with exit 64. Do not run the offline
clients on the board. A successful size query does not establish GPU
execution. Verify output, guard words and V3D counters separately during
the coordinated compute test. Leave system selection unchanged pending
the hardware review.
