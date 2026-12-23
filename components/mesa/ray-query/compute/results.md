# GTX 1070 Ti path tracing results

[Updated performance and second path-traced game](profile.md) · Earlier run on 16 December 2026 · Family-PC · Windows · NVIDIA 582.78 · PCI 10de:1b82 · [Build, limits and launcher](README.md)

**NVIDIA won every matched Quake II RTX test.** The repeatable one-bounce comparison gave NVIDIA 2.22 times the median frame rate. At those settings Command would have to save about 16.64 ms per frame to catch the stock pipeline. The second game, vkQuake, supports a shadow test only.

## Quake II RTX 1.8.1

Each run used the same unmodified executable, `q2demo1`, 631 timed frames and 1280×720 output. The table uses whole-game averages. The first row uses the median of three runs per backend. Treat each single pair as exploratory.

| Internal pixels | Indirect bounces | Runs per backend | NVIDIA FPS | Command FPS | NVIDIA ms/frame | Command ms/frame |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 640×360 | 1 | 3 | 73.39 | 33.05 | 13.63 | 30.26 |
| 640×360 | 2 | 1 | 63.32 | 27.72 | 15.79 | 36.08 |
| 1280×720 | 1 | 1 | 21.64 | 9.15 | 46.22 | 109.31 |

* One bounce at 50% scale produced 73.568840, 73.363556 and 73.389153 FPS on NVIDIA and 33.045300, 32.917732 and 33.285854 on Command. The run order was NVIDIA, Command, Command, NVIDIA, NVIDIA, Command. Counter atomics were off and the timed runs captured their screenshot after the demo.
* Two bounces produced 63.321625 and 27.717987 FPS. The separate 15-frame counter runs are excluded.
* At 100% scale, the individual runs produced 21.636263 and 9.147976 FPS. Both included a screenshot during the demo. These were manual runs outside the 50% scale launcher. The [earlier 960×540 profile](../native-results.md) involved game-specific shader changes and is excluded. This test does not establish 960×540 stability without that profile.

### What executed

The application generates and shades paths, samples lighting, and denoises the result. Stock launched without Command's layer and reported `VK_KHR_ray_tracing_pipeline`. The Command test selected the game's existing `VK_KHR_ray_query` renderer. The Windows layer builds acceleration structures with the shared Command Mesa builder, translates query instructions and runs Command's traversal and intersection routines on the GTX 1070 Ti. NVIDIA still supplies the underlying Vulkan compute driver. No system driver replacement, game-specific shader patch, game-specific branch in the layer, or ray-count reduction was used.

These numbers compare the two available end-to-end rendering paths. The machine lacks a stock inline-query control, so the gap includes the game's choice of shader path. We have no GPU timestamp breakdown for builds, traversal, shading or denoising. The gap grew from 16.64 to 63.10 ms as the pixel count quadrupled at one bounce. Measure GPU time by pass before assigning that cost to a specific function.

Saved configurations agreed across seven pairs after excluding `name` and `ray_tracing_api`. The extra pairs cover captures and short diagnostic runs. RTX and caustics were on, dynamic resolution, VSync, SLI and audio were off. The renderer reported no FP16 support. The game's [bounce control](https://github.com/NVIDIA/Q2RTX/blob/2ab526ae3840a42f0e92a888d0384c8603d0d6ff/src/refresh/vkpt/shader/global_ubo.h#L93) selects full-resolution diffuse and specular indirect lighting at 1 and a second bounce at 2. Its [lighting loop](https://github.com/NVIDIA/Q2RTX/blob/2ab526ae3840a42f0e92a888d0384c8603d0d6ff/src/refresh/vkpt/path_tracer.c#L1116-L1174) dispatches an additional indirect pass for that bounce. Reflection and refraction have a separate setting.

| Command counters | One bounce | Two bounces |
| --- | ---: | ---: |
| Full demo query dispatches | 3,155 | 3,786 |
| Full demo top-level builds | 1,262 | 1,262 |
| Recorded vendor ray launches | 0 | 0 |
| 15-frame diagnostic dispatches | 75 | 90 |
| GPU ray initializations in 15 frames | 22,229,664 | 25,686,050 |
| GPU commits in 15 frames | 12,094,319 | 16,355,373 |

Command translated four query modules. The extra bounce added one query dispatch per frame on both test lengths. GPU counters include all query types. A ray initialization is distinct from a whole light path and several candidates may commit during a traversal. The offline audit rejected a copied config with indirect bounces set to zero.

### Image checks

[measure.cpp](measure.cpp) compares decoded 8-bit RGB values in the 1280×720 PNGs. The tolerance column counts pixels where **every** channel is within one level. Mean error uses all channels. P99 and peak use the worst channel per pixel. The three dedicated one-bounce captures used cumulative waits of 120, 300 and 500. The short two-bounce capture used a wait of 12.

| Internal pixels and capture | Within 1 | Mean absolute error | P99 | Peak | PSNR dB |
| --- | ---: | ---: | ---: | ---: | ---: |
| 640×360, 1 bounce, first | 97.9873% | 0.320171 | 2 | 171 | 49.429 |
| 640×360, 1 bounce, second | 98.3766% | 0.086002 | 2 | 93 | 54.490 |
| 640×360, 1 bounce, third | 98.5443% | 0.114505 | 2 | 29 | 55.897 |
| 640×360, 2 bounces | 99.1071% | 0.084396 | 1 | 69 | 56.975 |
| 1280×720, 1 bounce | 97.2874% | 0.200386 | 3 | 175 | 49.320 |

The one-bounce frames have similar composition and lighting, with localized differences. A separate NVIDIA-to-NVIDIA repeat at the three checkpoints reached peaks of 171, 39 and 4. Run-to-run variation exists, but it does not explain every discrepancy. The samples do not establish pixel identity, equivalent motion quality or temporal stability.

## vkQuake 1.38.0

The [lightmap shader](https://github.com/Novum/vkQuake/blob/34ae0e8f848ee82df0e688cf78f760fb53c32e67/Shaders/update_lightmap.inc#L104-L112) asks whether a segment is occluded. It has no indirect light path for the layer to accelerate. A general query implementation cannot produce missing path-traced lighting while preserving the game's rendering decisions.

On the same card, stock vkQuake had no inline ray queries. With Command, the shadow-on control recorded 425,156 rays and 260,909 commits by present 384. Shadow-off recorded zero of each. The separate 969-frame `demo1` shadow runs at 640×480 yielded 787.7, 792.9 and 797.5 FPS. There is no matched NVIDIA shadow result or second path tracing benchmark here.

## Verification and evidence

The Linux ARM64 build passed 32 translation and SPIR-V validation tests across eight inputs with diagnostic counters both enabled and disabled. A validation run found a legacy acceleration-structure barrier left on the compute path. After translating the stage and access flags, the repeated check passed with two hits and six misses. The corrected DLL was used for the comparisons above. A fixed-step CPU vkQuake capture matched the CPU reference in all 307,200 pixels. The CPU checks do not contribute to the Windows timings.

The raw files are private in `work/ray-query-1216/compute/` under the Command OS checkout. Run `shasum -a 256 -c SHA256SUMS` there to verify the archives. The PC copies are under `%USERPROFILE%\command-build\rt1216`.

| Artifact | Contents |
| --- | --- |
| `compute-paths.tgz` | Final Windows launcher, explicit layer, manifest and hashes |
| `measurements.tgz` | Windows captures, saved settings, logs, audits and final PC state |
| `final-offline.tgz` | Linux tests, validation logs, CPU checks, three-frame RGB and repeat scores |
| `score-two.txt`, `score720.txt` | Additional PNG comparisons |
| `source-compute.tgz`, `source.sha256` | Private copy of the ray-query sources and documentation with hashes |

The original one-bounce and shadow cases are under `compute/runs`. The timing session was `239830609-10288` and the frame session was `239794359-39740`. The final launcher under `paths` rechecked all 14 earlier cases, then verified the four two-bounce cases under `paths/runs/240033343-23472`. Both Windows folders used the same DLL with SHA-256 `d834eb8a8a0026f40b95932f8173eb6c71452d35fc35936b5b7e69764f5ed38b`. The full-resolution runs are `cqn720` and `cqfinal720`. The separate one-bounce GPU counter run is `cqproof1`.

The Windows System log check from 13:22:27 to 13:46:46 local time found no NVIDIA driver events from `nvlddmkm` or events 41, 6008 or 4101. At the final check, no test tasks, game processes or turn locks remained. The Linux guest was stopped. The Pi 5 remains queued until explicit handback. No physical Pi test was attempted.
