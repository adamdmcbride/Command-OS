# Tessellation transfer and invocation controls

December 22. These two workloads distinguish corrupted interstage data
from duplicated writes. They do not change driver selection or API limits.
The PC and ARM64 software results below are independent of the Pi GL replay.

## GL 4.6 and ES 3.2 on Windows

On an Intel Arc B580, driver 32.0.101.9261, both WGL profiles passed
23,872 integer pixels each. The vertex → control and control → evaluation
edges reach 32 vec4s. Evaluation → fragment reaches 31 plus gl_Position.
A separate run with 32 plus position failed linking. That asks for 132
components against a limit of 128. Preserve it separately as an over-limit
case. Each intentional swap at width 17 produced 512 wrong pixels on each
of the three edges. A wide shader linking alone cannot establish this.

Build with LLVM MinGW 20261117 UCRT x86_64. Use cmd.exe redirection to
preserve CRLF and check each return code. The Rust reader requires the
observed driver identity and all four limit values.

```
clang++ -std=c++17 -Wall -Wextra -Werror -static -O2 transport.cpp -lopengl32 -lgdi32 -o tc2.exe
tc2.exe gl > tc2.gl 2>&1
tc2.exe es > tc2.es 2>&1
```

## Vulkan 1.4 on Linux ARM64

The independent pair ignores the atomic return values. The dependent pair
consumes the control result and includes a shader memory barrier in the
evaluation stage. Each process uses six pipelines and ten draws covering
static discard with and without a fragment shader, dynamic discard in both
directions, and reuse. Every draw checks 64 storage words including guards
and reads an available statistics result after a bounded fence wait.
The exact reader expects one patch, three evaluation invocations and one
update per corner for this diagnostic. Preserve additional invocations
for analysis. This expectation is not a general Vulkan requirement.

In a fresh little-endian Linux ARM64 SDK set OUT to an empty scratch
directory and VULKAN_HEADERS to the 1.4.363 include directory. Supply
the reviewed loader in OUT as libvulkan.so.1. The M5 run used loader
a77b2e6d9c7ef301bf61730a15dc83f6d41d650b769846e83c02ae0a6b0e3465.
Build from this directory with Bash.

```bash
set -euo pipefail
here=$PWD
p=$(realpath ../../../..)
(cd "$p" && sha256sum -c "$here/guards.sha")
cp ../{start.vert,control.tesc,evaluate.tese} empty.frag "$OUT/"
cd "$OUT"
for s in start.vert control.tesc evaluate.tese empty.frag; do
  glslangValidator -V "$s" -o "${s%.*}.spv"
done
glslangValidator -V -DCONSUME control.tesc -o return.spv
glslangValidator -V -DCONSUME evaluate.tese -o barrier.spv
for s in *.spv; do spirv-val "$s"; done
sha256sum -c "$here/spirv.sha"
{
  echo 'static const std::vector<uint32_t> programs[6]={'
  for f in start control evaluate return barrier empty; do
    echo '{'
    od -An -tu4 -v "$f.spv" | awk '{for(i=1;i<=NF;i++)printf "%su,",$i;print ""}'
    echo '},'
  done
  echo '};'
} > programs.hpp
for variant in SOFTWARE_TRIAL PI_TRIAL; do
  g++ -std=c++17 -Wall -Wextra -Werror -O2 -I. -I/usr/include/libdrm \
    -I"$VULKAN_HEADERS" -I"$p/perf/lanes/grouping" \
    -I"$p/vk14/regressions/uniform-buffers/readback" -D"$variant" \
    -g0 -fstack-protector-strong -D_FORTIFY_SOURCE=3 -fPIE -pie \
    -Wl,-z,relro,-z,now -pthread -s "$here/readback.cpp" -L. -l:libvulkan.so.1 -o "$variant"
done
sha256sum -c "$here/builds.sha"
```

On M5 in the command guest with /dev/dri absent, VK_DRIVER_FILES pointed
only at lavapipe (ELF c358e5a70683135b4ac224acdf4fa30ffd4115ce9469f4084c6ba35c744eb4ad).
Use the pinned loader and dependencies via LD_LIBRARY_PATH. With the
shader cache disabled the software build produced identical repeats for each
mode on LLVM 19.1.7 software Vulkan, 40 draws, 40 query pairs and 2,560
words total. Here both runs per mode use SOFTWARE_TRIAL. A wrong signal
was refused before drawing. PI_TRIAL rejected the software library
before READY. Neither rejection counts as a hardware test.

```bash
for m in independent dependent; do
  for n in 1 2; do
    printf G | timeout -k 1 18 ./SOFTWARE_TRIAL software "$m" >"$m.$n" 2>"$m.$n.err"
  done
done
```

For a separate supervised Pi run use PI_TRIAL with the absolute path to
the approved read-only V3DV ELF followed by the mode. Follow the
[parent checks](../../../../perf/lanes/grouping/DRAW.md) with the new
child hashes. Retain the render-only namespace, verified loader and
driver mappings, distinct DRM clients, parent reset and job counters,
temperature and time limits. After the single READY line on stderr
release exactly G within eight seconds only if identities and health
match. Enforce 15 seconds overall. Check clean exit, capture the two
streams separately and verify all 13 observations plus CSD growth. An
accepted log alone cannot prove a physical run. No installation is needed.

## Check saved streams

```bash
rustc --edition 2021 -Dwarnings verify.rs -o "$OUT/verify"
rustc --edition 2021 -Dwarnings --test verify.rs -o "$OUT/tests"
"$OUT/tests"
"$OUT/verify" arc "$PC/tc2.gl" "$PC/tc2.es"
for m in independent dependent; do
  for n in 1 2; do
    "$OUT/verify" software "$m" "$OUT/$m.$n" "$OUT/$m.$n.err"
  done
done
```

Use `verify pi MODE STDOUT STDERR` for a separately captured Pi pair.
[proof.sha](proof.sha) pins the raw Windows outputs and
[software.sha](software.sha) pins the four ARM64 pairs, the two refusal
pairs and the original ELF inspection. These files contain hashes only.
