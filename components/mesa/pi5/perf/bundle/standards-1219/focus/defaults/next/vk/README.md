# Private V3DV tests for boardup3

The M5 rebuilt these clients twice. Physical tests of this set are pending. The historical
discovery report pi-updates/b3default01/log/out line 80 identified Vulkan
1.4.370 with RT and host import advertised and UUID fe1b3bfd5d8c09929aae19040b02cc5b.
All paths below assume an independently verified copy on an ARM64 Linux
builder with no DRM, libdrm, Vulkan headers and loader 1.4.309, glslang and Rust.

## Build separately

Set D to the absolute path of components/mesa/pi5/perf/bundle/standards-1219/focus/defaults
and N to this folder. Start with the existing runtime/rt or runtime/host
README commands, including source.sha256 verification and flattening. The RT
and host copies require different observer.hpp and probe.cpp. For the additional
RT case only, after flattening into fresh scratch and before compiling, run

```sh
(cd "$N" && sha256sum -c rt2.sha256)
cp "$N/rt2/work.hpp" "$N/rt2/read.rs" "$N/rt2/test.rgen" .
for s in rgen rmiss rchit; do
    glslangValidator -V --target-env vulkan1.2 --vn "code_$s" -o "$s.h" "test.$s"
    glslangValidator -V --target-env vulkan1.2 -o "$s.spv" "test.$s"
    spirv-val --target-env vulkan1.2 "$s.spv"
done
flags="-std=c++17 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers"
g++ $flags -I. -I/usr/include/libdrm device.cpp probe.cpp -pthread -l:libvulkan.so.1 -ldl -o device
g++ $flags -I. trace.cpp -pthread -l:libvulkan.so.1 -ldl -o trace
rustc --edition=2021 -O read.rs -o reader
./reader --selftest
./reader --expected > expected.bin
echo '3445345e056e5da869aefcfe3187117e8a6db06e84843cbea4dc90b4b173be10  expected.bin' | sha256sum -c -
./reader expected.bin
```

Keep pintest and receipt.rs controls as documented. An independent integer
edge check predicted the digest above, with 160 hits each on primitive IDs
0 and 1, 320 misses, and 1280 guard words. Cross-check that the RT2 reader
rejects the original RT reference and vice versa. Both are 7680 bytes. The
same 10 command buffers still include just one BLAS and one TLAS build.
The new BLAS has two triangles and uses maxVertex 5. The SBT has one hit
group. The two alternating rows sample opposite sides, away from all edges.
Keep the unchanged test.rchit. A shim trace records only. Pin the binary and
reference independently because the transcript format is intentionally shared.

For host only, these are the original device.cpp hunks and header from
runtime/remap/retry. In the separate flattened host scratch before compilation

```sh
(cd "$N" && sha256sum -c host-profile.sha256)
cp "$N/profile.hpp" .
patch --batch --fuzz=0 -p1 < "$N/host-profile.patch"
```

Use the host build instructions, unchanged receipt and oracle. The profile
requires 4096-byte base pages, 256-byte buffer alignment, 65792-byte
requirements, masks 4 and 5, 69632-byte import. The 64 KiB transparent
hugepage policy alone does not determine the base page size.

## Preconditions for independent operator review

Keep each case in its own private read-only stage with a clean empty writable
working directory. Do not reuse old stage manifests. Require actual V3D
7.1.10.2, driverVersion 109457507 and API 1.4.370. The RT application requests
Vulkan 1.2 and three device extensions. Host requests 1.3 and maintenance4.
Require signed-off scope, boot, mapping, reset, engine and recovery checks
as in the parent runtime documents, including 31 zero checkpoints. Never
stage trace, a shim, feature overrides or other layers.

* Rehash the selected Broadcom provider (see the two pins below)
  and the isolated temporary copy. A bind of the installed root-owned library
  fails the mandatory UID 1000 seal. Use the verified copy at
  /run/command-clear40/driver.so, the client at device, and private icd.json
  7e86c706fe086d4e5c3b4cad39a475c8ec963f8af6814d43b62981e52eaf93ed.
  Require UID:GID 1000, owner-only 0500 device, 0400 driver and manifest,
  an executable read-only mount, and VK_DRIVER_FILES=/run/command-clear40/icd.json.
* Check the native loader ab5faeca1e636dcefeb7563da5ff73a8175fc7d14ed90c887e31ab430cfa24a4,
  libdisplay-info.so.2 f0eb42a867019d823099d5f50b943c54e47a06dfe0729ebc83ead2271ffbc49d
  and actual dependencies including Expat. The CTS private loader is different.
* RT needs renderD128, the two monitored V3D identities and logical CSD growth.
  Host additionally requires USERPTR parameter 256 equal to one, O_RDWR
  udmabuf access in the real isolation, ten logical TFU completions and zero
  original TFU completions. Check both windows including aliases. Preserve
  full 655360-byte host output. An advertised extension proves no transfer.

For a b47f8edd control use nextvk1-run.root with driver.so
b47f8edd3bfee477a213847635a464dd30dc085eacf3cea808eace6640b4f187.
For the scheduling candidate use nextvk2-run.root with driver.so
3341efa89e144840a70b29cf5071dd63370d31645d4f42e979fb3f132bc51492.
Select one after verifying the active provider, require its exact hash
in both places, and keep the other outside the test namespace. The
rebuilt host and RT device, icd.json, reader, receipt and expected.bin
hashes matched their respective prior sets. See the two files.sha
lists under ../evidence/nextvk2-run.root. Each V3D shim run emitted
an unknown GET_PARAM 4096 diagnostic. Ten command buffers were recorded
without submitting. All host transfer checks here are offline references.
