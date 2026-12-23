# V3D 7.1 geometry image writes during feedback replay

The private source pin is Mesa 5040b58efe plus export
de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234.
The original src/gallium/drivers/v3d/v3dx_draw.c digest is
9ce1272fd21d4d9bd09063458423953b8a9e61900371f353e346436e35aadcdf.

Only replay.patch belongs in a candidate. The existing draw-feedback.patch
is an independent prerequisite for the ES entry points. Desktop GL works
through its existing core functions.

## Failure path

* The GL core passes a count_from_stream_output target and a zeroed draw
  range. EndTransformFeedback retires the previous target through
  v3dx_state.c:1491 before it is reused by a later draw.
* Image writes in the GS activate command_geometry_stride through
  v3d_program.c:596–599 and geometry.cpp:175–189. The bin program saves
  output records and the render program reads them. The allocation needs
  one record per primitive per instance.
* In the original v3dx_draw.c:1891–1916 a feedback replay has an indirect
  descriptor but no command buffer. It misses both the indirect-buffer
  conversion and direct record allocation and returns before line 2175
  could resolve the count. The GL error state alone cannot catch this.
* The fix uses a local zero-based draw for this one case. It keeps the
  instance count, trim rules, zero-work returns, allocation bounds, image
  validation and actual indirect-buffer path. It leaves generic feedback,
  unsupported GS layouts and tessellation routing unchanged.

## Focused checks

Build gs.cpp with C++17 and -lEGL -lGL. The test refuses /dev/dri. Use
fresh processes and shader caches under the existing surfaceless EGL
harness. The input VBO contains zeros and has a four-byte stride to keep
the unrelated llvmpipe zero-stride issue out of this probe.

* reference and software-es require llvmpipe and check 256 red-channel
  words per run in an 8 by 4 R32UI texture. This includes all guard texels.
* desktop and updated require the V3D shim, in GL and ES respectively.
  Compare an independent uninstrumented pair first. An unseeded shim has
  empty counters. It cannot establish correct replay or image writes.
* For separate disposable copies of both drivers add observer.patch and
  synthetic.patch. The latter derives a point count from
  the CPU cursor of the single VS output. Do not apply the earlier
  ../observe.patch. Reject unexpected errors or SYNTHETIC_REFUSED.
  Require synthetic counts 5 and 2, never a fabricated positive count for
  the empty capture. Compare the GS_BEGIN labels and GS_RECORD rows. The
  following outcomes were checked on the M5.

| Label | Parent | Fixed vertex count and instances |
| --- | --- | --- |
| ordinary | 5 × 1 | 5 × 1 |
| replay | Refusal | 5 × 1 |
| ordinary3 | 5 × 3 | 5 × 3 |
| replay3 | Refusal | 5 × 3 |
| zero | No record | No record |
| replaced | Refusal | 2 × 2 |
| empty | Refusal | No record |
| after | 5 × 1 | 5 × 1 |

All records must start at zero. For these point draws the nonzero record
byte count must equal stride times count times instances. Check a clean
candidate rebuild, then reverse it to the exact parent. Neither synthetic
counts nor software texels establish any physical V3D result. Actual
execution, lines, triangles, GS atomics and resource failure controls
remain separate checks. The debug counter substitution does not ship with the candidate.

## M5 results

The gsrecords2 job built the ARM64 driver in the order below.
The parent includes the ES 3.2 replay entry points.

| Arm | Gallium digest prefix | Scope |
| --- | --- | --- |
| before | aac2a51e | Base driver |
| traced | ad32bc8c | Parent plus both diagnostics |
| resolved | e2b19417 | Diagnostics plus replay.patch |
| fixed | b8f8d5bd | Only replay.patch added to parent |
| reversed | aac2a51e | Exact parent |
| repeat | b8f8d5bd | Identical rebuild |
| complete | 4bb6f133 | Fixed plus active.patch and retained.patch |
| restored | aac2a51e | Exact parent |

The reader checks eight cases per profile per repetition, totaling 256
simulated GL and ES calls across the eight arms. The parent refused four
calls per run. The corrected trace recorded two 120-byte rows for five
points, two 360-byte rows for fifteen points, 96 bytes for four points and
120 bytes for the final ordinary draw. Every processed vertex used 24 bytes.
The zero and empty draws emitted no record. Parameter 4096 and one failed
export per finish remain fixture limitations. Reject both on the Pi.

The independent gscombined1 job built llvmpipe 0ba11c06 with draw-feedback,
vertices, retained and active. It has no V3D changes. All 1,024 red-channel
readbacks across the four runs matched. The same build also passed the
sixteen non-GS-image runs in the [software tests](../softfix/README.md),
checking 6,080 more words. No hardware results are inferred.

Compile check.rs with Rust 2021. Run it with arguments shim shim and
software software from here. Run the softfix reader against this
software folder with joined as its second argument.

See the [combined driver tests](integrated/README.md) for the separate
synchronization controls and the fleet25 production build.
