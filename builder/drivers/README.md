# Rebuild Command driver sources

The [disk image builder](../clean/README.md) uses Mesa 26.3.2. This tool reconstructs the separate Mesa 27 development sources for the Pi 5 and Intel Haswell. You can inspect the hardware-specific changes without replacing a working graphics stack. No private Mesa repository, extracted device files or credentials are needed.

## Verify the kernel changes

Run from the checkout root on Linux or macOS with curl, a C++20 compiler, Git and
sha256sum or shasum. These commands only write to a new temporary directory.

```sh
set -eu
work=$(mktemp -d)
c++ -std=c++20 -Wall -Wextra -Werror builder/drivers/kernel.cpp -o "$work/kernel-source"
"$work/kernel-source" pi5 "$work/pi-kernel"
"$work/kernel-source" intel "$work/intel-kernel"
cat "$work/pi-kernel/verified" "$work/intel-kernel/verified"
```

The [Pi 5 driver series](../../components/pi5/kernel/board/r28/source/README.md)
and [HSW13 to HSW14 changes](../../components/intel/macbookpro11/kernel/hsw14/README.md)
are verified against the affected upstream files. Inspect the resulting
subsets under `source` and the reverted copies under `reverse`. This checks
source integrity without compiling a kernel or selecting it at boot.

## Reproduce the Mesa sources

From the repository root on Linux or macOS, use a C++20 compiler, Git, tar, curl and sha256sum (shasum on macOS). Allow 5 GiB of temporary space for both targets. Use a fresh output directory on each run.

```sh
set -eu
work=$(mktemp -d)
c++ -std=c++20 -Wall -Wextra -Werror builder/drivers/main.cpp -o "$work/driver-source"
mesa=https://gitlab.freedesktop.org/mesa/mesa/-/archive
pi=2054aebe68aaef8082a7126543acfffe1a2b1234
intel=7fb148e3c7381f7d093cc7bff94ffdbe547a2fd7
curl -qfsSL --retry 3 "$mesa/$pi/mesa-$pi.tar.gz" -o "$work/pi5.tgz"
curl -qfsSL --retry 3 "$mesa/$intel/mesa-$intel.tar.gz" -o "$work/intel.tgz"
"$work/driver-source" pi5 "$work/pi5.tgz" "$work/pi5"
"$work/driver-source" intel "$work/intel.tgz" "$work/intel"
cat "$work/pi5/verified" "$work/intel/verified"
echo "$work"
```

The program checks the SHA-256 of the upstream archive before unpacking, checks each patch and compares Git trees at the checkpoints in the series files. It exports each variant to its own directory, reverses the changes in the index and verifies the original upstream tree. A target gets its `verified` file only after all of those checks succeed. Treat interrupted outputs as incomplete.

| Directory | Source selection |
| --- | --- |
| pi5/pi5-base | Pi base before provider-specific changes, corresponding to the de4ef023 export |
| pi5/pi5-control | Pi V3DV grouping control with the draw counter fix |
| pi5/pi5-dense | Isolated tessellation experiment with a known regression in its widening prerequisite |
| pi5/pi5-v3dv | Experimental Vulkan series |
| pi5/pi5-gallium | Experimental V3D OpenGL and EGL series including the widening change |
| pi5/pi5-rusticl | Separate Pi OpenCL series |
| intel/intel-joint-v | Joint V desktop graphics through patch 17 |
| intel/intel-bs | Experimental graphics through patch 39 |
| intel/intel-bw | [Additional EGL, Crocus, HasVK and OpenGL ES changes](../../components/intel/mesa/iris-bw) on BS, reversed to the exact BS tree before continuing |
| intel/intel-waits | Experimental EGL server waits and threaded rendering changes on BW. Rebuild all client libraries together when reviewing this tree. The Intel image uses Joint V. |
| intel/intel-rusticl | Separate Rusticl and Zink tree with the event changes |

The [Pi build notes](../../components/mesa/pi5/perf/bundle/standards-1219/focus/defaults/defaultpack22/README.md) distinguish the three provider builds. Keep the optional [OpenCL loader](../../components/mesa/pi5/perf/bundle/standards-1219/focus/defaults/loader-gap22/README.md) separate, including its upstream license. The [Intel overlay](../../components/intel/mesa/iris-bs/README.md) supplies the graphics and runtime hashes. The Intel base patch reconstructs the original development tree, including its omission of 48 upstream package helper files. The added HasVK NIR source originates in the Command HasVK 15 patch.

The separate [Intel memory experiment utility](../../components/intel/mesa/README.md) still requires Rust 2021. Supply the generated Git object store in the same session before garbage collection.

```sh
rustc --edition 2021 components/intel/mesa/iris67/replay.rs -o "$work/replay"
"$work/replay" "$work/intel/upstream" --export-iris88-spans "$work/iris88"
```

The manual [driver verification workflow](../../.github/workflows/drivers.yml) runs these checks on a fresh Linux VM and builds the optional Khronos loader to inspect its versioned symbols. Source equality alone cannot establish a working GPU binary, hardware conformance or frame rate. Historical experiment logs and machine-specific boot files are outside this build.
