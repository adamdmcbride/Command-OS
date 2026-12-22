# Iris 5100 compiler and ray tracing tests

These are per-process Mesa 27 experiments for the Intel MacBookPro11,1.
See [the hardware results](RESULTS.md) for the exact combinations tested.
Use the [Iris67 toolchain and device setup](../iris67/README.md).
The existing exports keep their original patch lists. None of the new
exports needs the unpublished Highwater file.

## Use the opt-in package

On the Intel Mac choose a dedicated working directory under your home
directory. For an executable specified by absolute path in `APP`, use
one of the following launchers. The middle command selects Zink.

```sh
pkg="$HOME/.local/share/command-os/iris/iris68-e"
"$pkg/graphics/iris-graphics-unified" "$APP"
"$pkg/compute/iris-opencl31-unified" "$APP"
"$pkg/compute/iris-opencl31-unified" --crocus "$APP"
```

Normal application launches continue to use the prior defaults. Keep
`HASVK_RT_PIPELINE=1` scoped to individual ray-tracing tests.

## Rebuild

From the Command OS root, set `MESA` to the repository with the base tree
listed in [the driver index](../README.md) and `WORK` to a new build area.

```sh
rustc --edition=2021 components/intel/mesa/iris67/replay.rs -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris68-vk "$WORK/hasvk"
"$WORK/replay" "$MESA" --export-iris68 "$WORK/gallium"
"$WORK/replay" "$MESA" --export-iris68-cl "$WORK/crocus-cl"
"$WORK/replay" "$MESA" --export-iris68-rt "$WORK/rt"
```

The verifier checks the source tree after each additional patch, exports to
a new directory and reverses the series in an isolated Git index.

| Export | Changes relative to Iris67 | Final tree |
| --- | --- | --- |
| `--export-iris68-vk` | 58 plus loop layout | `93d4378727df65e7e63824d522da9687dd2f340d` |
| `--export-iris68` | 59 plus generic pointers and loop layout | `655f486424bdf1ff00b797d03ab1e64ec9b4d3a2` |
| `--export-iris68-cl` | Gallium above with a per-kernel width limit for Crocus | `03d605a8331807cd0e898bec61bb4d9fe6a0f26c` |
| `--export-iris68-rt` | HasVK above with double-precision vertex input for acceleration structure builds | `2a8254a37d51face1f18757b6658eb8d92ad062c` |

The [initial six library hashes](BUILD.sha256) pair HasVK from the first
export with the GL and Rusticl libraries from the second. The two other
exports isolate follow-up changes for testing. The [follow-up hashes](FOLLOWUP.sha256)
record the GL binaries in `b/`, Rusticl libraries in `c/`, HasVK libraries
in `d/` and the additional probes.

## Compiler changes

* [Loop layout](loops.patch) reuses the early compaction and full-size
  branch handling from the separate Highwater work. It also handles the
  vec4 generator. The original compiler inserted forward ELSE and backward
  WHILE pairs during emission. On Haswell, the final pass replaces reachable
  relay pairs with NOPs and points the loop branch directly at its target.
  Relocation and debug offsets stay in place. If the final distance still
  exceeds the signed displacement in the [Intel instruction reference](https://cdrdv2-public.intel.com/690808/intel-gfx-prm-osrc-hsw-commandreference-instructions_0.pdf#page=96),
  the compiler rejects that variant. Long conditional branches that overflow
  before layout can still fail.
* [Generic pointers](generic.patch) opt the Mesa Intel 8086:0a2e Zink
  device into Rusticl generic pointers when shaderInt64 and device addresses
  are present. The compiler chooses the encoding by the SPIR-V and device
  pointer widths. Both 32-bit and 64-bit applications use the 64-bit device
  format on Zink. Dynamic local arguments carry the same address-space tag
  as static local data. Constant memory stays outside the generic modes.
* [Crocus width handling](narrow.patch) marks CL kernels in the cache key.
  For a variable-size kernel with no required width, a SIMD32 layout failure
  can leave an emitted SIMD16 program usable. The reported kernel limit and
  subgroup queries must agree with what can still be dispatched.
* [AS vertex decoding](fp64-as.patch) uses Mesa's leaf shader override for
  HasVK. It reads two or three double components, ignores any fourth
  component and converts to the float coordinates stored in the BVH.
  Other backends use their existing leaf shader.

## Reading the results

Build [verify.rs](verify.rs) with Rust 2021. It requires a named library,
active i915 buffers, normal process completion, no software driver, and the
specified output. Use [cases.rs](../iris67/cases.rs) alongside it for the
Khronos case lists. A successful compiler invocation alone cannot establish
that a loop executed correctly. In particular, omit GLPROBE_COMPILE_ONLY.

```sh
rustc --edition=2021 components/intel/mesa/iris68/verify.rs -o "$WORK/verify"
"$WORK/verify" clbg/hasvk64.so "$RUN/run.log" 'PASS generic' 'PASS farloop' 'RESULT 4/4 passed'
```

For the four-case test pass `generic vec3conv vec3race farloop` to
[clprobe](../gl/probes/clprobe.cpp). The additional `farloop_limit` probe
queries the per-kernel maximum, checks oversized dispatch rejection where
applicable and runs the largest tested power-of-two group up to 1,024.
For RT use the [66-case list](../iris67/tests/lists/rt.txt) with
`HASVK_RT_PIPELINE=1`. The original failing case was
`shaderRecordExplicitSTD430Offset_1` from
[Vulkan CTS 1.4.7.1](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_tracing/vktRayTracingMiscTests.cpp).
