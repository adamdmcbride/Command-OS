# Outstanding Vulkan feature bits

The V3DV 8bb810b7 shim reported 127 true and 23 false aggregate feature
fields. All 15 fields in the Vulkan 1.3 struct were true. The 23 below are
the specific false values, grouped by implementation dependency. These
are support bits. They do not measure how many mandatory behaviors are
correct, and they are distinct from an application's enabled feature chain.
Keep each false until the corresponding path works. A negative control
still needs to fail cleanly on unsupported hardware.

| Fields | Proof needed before advertising |
| --- | --- |
| v10.sparseBinding, v10.sparseResidencyBuffer, v10.sparseResidencyImage2D, v10.sparseResidencyImage3D, v10.sparseResidencyAliased | Establish kernel virtual-address ownership, page binding, sparse format and granularity queries, cross-queue bind dependencies, alias visibility, unbound reads and safe unbind. |
| v10.sparseResidency2Samples, v10.sparseResidency4Samples, v10.sparseResidency8Samples, v10.sparseResidency16Samples | Test residency per supported raster sample count after sparse binding. Confirm format support first. |
| v10.shaderResourceResidency, v10.shaderResourceMinLod | Exercise SPIR-V residency codes and minimum LOD separately in the compiler, then verify defined texels at unmapped boundaries and fractional clamp transitions. |
| v10.shaderStorageImageMultisample, v10.variableMultisampleRate | Check per-sample storage reads and writes, format flags, attachment-free subpasses and rate changes. |
| v11.protectedMemory | Requires actual isolated storage and protected queue execution. Ordinary CPU-visible allocations cannot supply that guarantee. |
| v11.storageInputOutput16 | Test packed stage interfaces, component masks and flat/interpolated precision across vertex, tessellation, geometry and fragment stages. |
| v12.bufferDeviceAddressCaptureReplay, v12.bufferDeviceAddressMultiDevice | Require address reservation and deterministic replay, and a real multi-device address contract respectively. Test separately. |
| v12.shaderBufferInt64Atomics, v12.shaderSharedInt64Atomics | Validate atomicity under contention and memory ordering at each scope. Two independent 32-bit stores cannot provide this. |
| v14.stippledBresenhamLines, v14.stippledRectangularLines, v14.stippledSmoothLines | Check clipped segments, factor boundaries, stipple phase, primitive restart and sample coverage separately for each raster mode. |
| v14.vertexAttributeInstanceRateZeroDivisor | Bind a distinct element at firstInstance. Test nonzero bases, direct, indirect, counted and GPU-generated draws, dynamic input, robust bounds and concurrent command buffer reuse. A maximum positive divisor is not equivalent. |

The source for this list is [the raw return](evidence/shim/vk1.tsv). The
JSON loader and a DRM test double were selected for this run. Confirm on
the current board with the normal provider. The no-device environment also
lacks ordinary access to platform services such as udmabuf, so use its
extension results only to target investigation.

## Extra device feature fields

The extension probe collected an additional 157 boolean fields across 67
advertised extension structures. 104 returned true and 53 returned false.
Examples include true rayQuery and rayTracingPipeline, but false indirect
acceleration structure builds, host acceleration structure commands and
mixed capture/replay of ray tracing shader group handles. Inspect the
[raw fields](evidence/shim/ext1.tsv) for the individual values. The
[driver record](evidence/shim/ext1.err) identifies the driver and cache.
Each structure gets its own features2 query, avoiding duplicate structure
types within a single chain. The 150 core fields and all extension names
matched the first capture exactly.

[extra.cpp](extra.cpp) considers Vulkan device extensions, omitting
provisional and platform-specific declarations. It collects direct
structures in unconditional require blocks that extend features2 and
omits boolean names already in the aggregate core set. This method
does not resolve type aliases, conditional requirements, or additional
fields behind platform and beta guards. Some different structures can
describe related functionality. Never use the number of true fields
as a conformance percentage.

Use a new build directory after generating features.inc. The generated
extra.inc has 410 fields across 227 declarations. The executable queries
only those whose owning extension is reported. The two larger job plans
stopped before the build because available guest memory was under 4 GiB.
The bounded single-source job extraquery3 used a 1 GiB memory limit and
the small-job 3 GiB availability check. Both ARM64 compiles matched
bd378e39bf672a554ad5459a77eac695903733818b25e00609367a658ef00d94.
Two identical shim responses matched 7392fc5b. The Rust verifier checks
the base return, extension ownership, names, values and exact set.
Use a validated same-session core capture as the reference on hardware.

```sh
c++ -std=c++17 -I"$LIBXML_INCLUDE" "$SOURCE/extra.cpp" -lxml2 -o extra
./extra "$XML/vk.xml" >extra.inc
cp "$SOURCE/vk.cpp" .
git apply "$SOURCE/probe.patch"
shasum -a 256 -c "$SOURCE/extended.sha"
# ARM64 compile with Vulkan-Headers 1.4.370 and matching loader
c++ -std=c++17 -O2 -DCOMMAND_EXTENDED_DISCOVERY -I"$HEADERS" vk.cpp -lvulkan -o discovery
rustc --edition 2021 --test "$SOURCE/verify.rs" -o tests && ./tests
rustc --edition 2021 "$SOURCE/verify.rs" -o verify
./verify extra.inc "$SOURCE/evidence/shim/vk1.tsv" "$SOURCE/evidence/shim/ext1.tsv"
```
