# Intel Haswell Mesa 27 overlay

This directory holds source deltas for the Intel graphics experiments through Joint BS. Keep it separate from the platform's default driver selection and the Iris74–82 memory-window experiments. The two inputs below share a common Mesa ancestry but have different compiler and Gallium changes.

## Required source

Start with the Command OS Intel Mesa export utility in `components/intel/mesa/iris67/replay.rs` and its patch manifests. It expects Mesa base tree `d8ea3a6ac31f9766977b513978bcb18e35147fff`. Use separate clean output directories.

| Target | Export option | Starting Git tree |
|---|---|---|
| Crocus, HasVK and EGL | `--export-iris73-regions` | `b0affd74e21a219dee082833ba5f740f66648d5c` |
| Rusticl with Zink | `--export-iris68-cl` | `03d605a8331807cd0e898bec61bb4d9fe6a0f26c` |

The paths in `files.sha` and `series.list` are relative to this directory. Verify `files.sha` before use. Apply each listed graphics patch in order using `git apply` from the graphics source root. Patch 06 supplies the transform feedback helper and 09 supplies the bind planner. Keep those additions even if the integration hunks apply without them. Both Highwater compiler patches belong together. Select one endpoint below.

| Last patch | Source checkpoint | Git tree |
|---|---|---|
| 17 | Joint V graphics | `a8bfb406d19f1c2695c53086aa00f5a0c203dee3` |
| 19 | Joint X before the later graphics series | `c74b071bdc12fa4ef29bf4c1e2142c0ae5e2afdc` |
| 37 | Joint BM and BN | `7036423e604d50caf505af660df7c99070d8457a` |
| 39 | Experimental BS graphics | `773539d0eaac21255e4a0abecd4aea7d15031716` |

The original driver builds used separate x86-64 and i686 build directories, Crocus Gallium, intel_hasvk Vulkan, DRI GLX, EGL, GBM, GLVND, GLES and C++17. Keep the matching DRI and EGL libraries together, especially after the reusable sync patches. Patch 12 preserves the original i686 read-only dispatch experiment. Avoid duplicating it with another source edit. Avoid forcing feature switches or version overrides in a system profile.

For the separate compute target, apply only `rusticl/events.patch` to its starting tree. The result is `b07cb0e3d47a5d86e47841f99b57d52f0e5d3b21`. The original Rusticl linkage uses both 32-bit and 64-bit Mesa libclc SPIR-V modules from the mesa-libclc 22.1.8.3 package. Verify the two external modules against `hashes/libclc.sha`. The third entry is the package metadata template. Obtain these inputs separately. Zink uses the HasVK ICD at runtime. The graphics and compute trees are deliberately separate.

## Source checks

[Patch tree IDs](hashes/trees.txt) correspond to the Git index after each entry in [the graphics series](series.list). Starting at the declared base, use `git apply --cached --whitespace=error-all` on a disposable index and compare `git write-tree` after every step. Reverse the list with `git apply --cached -R` and require the original tree. Do the same for the separate Rusticl patch. To check file contents on exported trees, run the corresponding hash check from the Mesa source root.

| Manifest | Checkpoint |
|---|---|
| hashes/preimage.sha | After patch 19 |
| hashes/postimage.sha | After patch 37 |
| hashes/graphics.sha | After patch 39 |
| hashes/runtime.sha | After the Rusticl overlay in the separate source tree |

This is a source overlay. It supplies no system image, prebuilt libraries, firmware, loaders, boot configuration or conformance claim. The private experimental paths include a bounded direct-draw ordering path and a dynamic tessellation specialization with up to 32 variants per eligible pipeline. Review application coverage and pipeline creation cost before enabling them. The clean OS image still needs its own reproducible cross-toolchains, runtime dependencies and provider packaging.
