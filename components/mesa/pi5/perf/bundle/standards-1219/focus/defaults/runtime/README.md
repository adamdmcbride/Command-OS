# Pi 5 V3DV host transfers and ray traversal

These are two separate private operator candidates. Both use the
[existing feature patches](../README.md) over the focus build. The
build and the offline controls passed. Neither test has a hardware
result from this build. No boot files or installed drivers are included.

## Exact inputs

M5 directory `~/Developer/command-build/command-os/work/binary1219.pHGnNBwD`
holds `proof1220-t1.sha` with 304 checked entries, SHA-256
`653bea74c701d7f9fad2074cab42724e4a0d549e907b10be3af9562ea1c77031`.
Use hostRT1.sha for the driver and hostRP2.sha for the clients.
The two source manifests in this directory reference shared inputs by
relative path. Verify those manifests in their respective directories
before creating flat scratch copies with the uapi subdirectory.

* Apply the full focus delta to Mesa 5040b58efe, then rt-default.patch
  and host.patch from ../vk. The ARM64 Broadcom ICD was built twice.
  Undoing both deltas reproduced 51f391a1. Undoing the full patch
  returned to the clean source. The 22 needed libraries and 648 imports
  match the earlier dynamic texel trial. Compare actual target mappings
  and loader resolution again for the new boot.
* The first clients build produced both hardware executables and
  stopped at a missing Rust compiler. The second used the existing
  private SDK overlay containing Rust. Both executable hashes matched
  the first attempt and a repeat compilation within the second build.
  Neither client would run without the real device. Both returned 64.
* The tests share the same stage path. Use only one verified directory
  at a time. Keep the device file executable and the driver and manifest
  read-only. The private parent must verify all identities, prevent
  overrides and alternate providers, record both client identities and
  prove external counter growth. Require independent cleanup and
  restoration between trials. No trace binary belongs on hardware.

## Operator evidence

In `rtproof2.clients2`, verify trial.sha with SHA-256
`e2181a053c132094e2f99fc035cf964c0d7a0067a1d6300882b34b214345f2a3`.
For each selected test verify stage.sha in its directory and retain
expected.bin on the observer side. Both sets contain the driver
`c3d19423d6be98477d3ed80bdafd817dfbf6e88623d6b072bd72fe9a9bb82d3f`
and icd.json
`7e86c706fe086d4e5c3b4cad39a475c8ec963f8af6814d43b62981e52eaf93ed`.

| Test | Device SHA-256 | Output bytes | Logical client |
| --- | --- | ---: | --- |
| [Host](host/README.md) | `f7aaf2f80d77ffed95eaf1322fe5dda7e8b105ccd9e50cf4b7a29ba881af8d6d` | 655360 | TFU |
| [Rays](rt/README.md) | `12f17c41c12224e7f3bf0a27a5eb8e7e878fc92aa2edeb1a14c83396941708aa` | 7680 | CSD |

```text
3c2a16187f67c8d770bd4463bcfa761430d60c6540afc2110ed96f2489e6910f  host/stage.sha
f3f985d6c10409bfbc9a461734b17b200395b0f7fe95d428bc29be57ed0f0afd  rt/stage.sha
134f753692f5bf2a9c179bfeba864908c99cdf13cf9ead3caddab8711291ac06  host/expected.bin
ada58ee7527f54b18bce7c74974725b21d4c3d68fb3fc67b058a14ad5c14f45a  rt/expected.bin
```

For host imports require the [USERPTR query](../kernel/README.md)
on an independently identified compatible kernel, and a real cached
memory type in V3DV. The standalone control image and the later combined
board kernel are different builds. The rays test does not depend on
the host pointer feature. For each require complete logs and a new
words.bin from that execution. Validate both the transcript and the
bytes against independent references. Preserve any reset, power,
memory, cooling, fence, identity or provider failure as a stopped trial.

## Offline results

The host verifier refused 332 corrupted payloads and 174 invalid
transcripts. The ray verifier rejected 7682 mutations and its independent
transcript checks passed. The shared role test covered 33 observations,
357 injected faults and 28 metadata checks. All three shaders passed
SPIR-V validation. The no-device V3D control recorded the same ten ray
command buffers twice, including two acceleration structure builds in
the first command of each run. The previous driver refused extension
discovery before recording. The shim reported its known unsupported
priority-mask parameter 4096. Do not ignore diagnostics on real hardware.
No recording was submitted and neither reference file is GPU output.

The separate r28 OpenCL evidence in Command OS commit `2141779bf36`
records a targeted physical success with the original r28. It cannot
qualify the combined kernel or the Vulkan clients.
