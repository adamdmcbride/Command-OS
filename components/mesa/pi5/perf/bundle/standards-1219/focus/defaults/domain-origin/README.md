# Dynamic tessellation domain origin on V3DV

[origin.patch](origin.patch) implements the tessellation domain origin
member of VK_EXT_extended_dynamic_state3 in a private driver for V3D 7.1.
The installed Vulkan 1.4 parent 8bb810b7 has the extension but reports
this field false. Mesa already records the command and supplies the
static pipeline value when binding a pipeline. Use that common state
when computing TES winding, and emit a new shader state record on an
origin transition. Consume the dirty bit only for tessellation draws.
This removes the duplicate fixed pipeline field. The new support bit
uses the same hardware predicate as tessellationShader. Applications
must still request the feature and use the corresponding dynamic state.

## Reproduction

Use the private Mesa 5040b58efe export de4ef023 with discard, packing,
schedule and counter patches as pinned in the domain5 job. Do not stack
any additional experimental queue, counter or zero-divisor changes.
The [trace patch](trace.patch) only records the actual clockwise field
during packet construction. Keep it out of the driver candidate.
[probe.patch](probe.patch) adapts the existing test. From Command-OS
revision c8bcc98a126 copy components/mesa/pi5/vk14/tools/vkt.h and
regressions/submission-replay/{matched.cpp,scene.inc,match.vert,
match.tesc,match.tese,match.frag} under the same vk14 directory into
an empty scratch folder. Use the pinned Mesa include/vulkan/vulkan.h.
Use a Linux ARM64 guest without DRM, with matching headers, shader
compiler and the no-device shim. In that scratch folder run

```sh
shasum -a 256 -c "$SOURCE/harness.sha"
git apply "$SOURCE/probe.patch"
cp "$SOURCE/"{origin,trace}.patch .
cp "$HEADERS/vulkan/vulkan.h" .
shasum -a 256 -c "$SOURCE/inputs.sha"
sed '/^static int vkt_fail/,$d' vkt.h >vkt-api.h
echo '#endif' >>vkt-api.h
g++ -std=c++17 -O1 -Wall -I. -I"$HEADERS" matched.cpp -ldl -o probe
for shader in match.vert match.tesc match.tese match.frag; do
  glslangValidator -V "$shader" -o "$shader.spv"
done
test ! -e /dev/dri && LD_PRELOAD="$SHIM" MESA_SHADER_CACHE_DISABLE=true ./probe "$ICD" "$PWD" after
rustc --edition 2021 "$SOURCE/verify.rs" -o verify
./verify "$SOURCE/evidence"
```

Use before for the original and restored builds. The runner checks
tessellation capability, enables the new field only on the candidate
and verifies the original refusal to advertise it. No version override
or hardware submission is involved.

## M5 results

The six builds in [build.txt](evidence/build.txt) are the original, traced
original, traced candidate, uninstrumented candidate, repeat and rollback.
The last line is the rejected domain4 trace. That trial retained a second
unconditional call to the state emitter. It produced redundant records
and is excluded. The first preparation stopped on memory availability
and the next on a header path. domain3 recorded the original correctly.
domain5 used two compile workers and a 2400 MiB memory cap. The original
and restored binaries matched 8bb810b7. Both candidate binaries matched
4b53780a. Dependencies were unchanged. The preexisting shim message
about DRM parameter 4096 appears in all six logs and is checked exactly.

The original and replayed pipeline each use three static cases (implicit
upper-left, explicit lower-left, explicit upper-left). Clockwise state
was 110011. The dynamic trials use two different initial configurations,
each with original and replayed pipelines. For six draws in each trial,
the sequence 011001 or its inverse has four distinct consecutive states.
All 24 dynamic draws produced the expected 16 records, including changes
between successive draws. The reader compares the entire trace and the
return marker for each build.

The M5 folder command-os/work/api1221.uIUi9FfO/domain5 retains the
unselected vulkan.so. Actual front/back color and culling readback,
quad and isoline domains, secondary command buffers and mixed pipeline
rebinding remain to be tested on V3D before default promotion.

## Feature discovery

domaincaps1 loaded the uninstrumented candidate twice under the same
simulated device as the [extension inventory](../registry/VULKAN.md).
The before and restored captures matched the earlier driver exactly.
The only TSV change was extendedDynamicState3TessellationDomainOrigin
from 0 to 1. Of the 157 extension fields, 105 reported true and 52
false. All 150 core fields and all extension names remained identical.
The [candidate capture](evidence/caps/fixed.tsv) is for offline review.
