# Private replay and operator review

These are reproduction instructions for the original client. Use
[the newer procedure](livew/README.md) for operator review.

Use an isolated working directory, free-space checks and the usual quiet
and build locks. Set SRC to this directory, G to the glmark2-data/shaders
directory in the verified fps-window-1221 kit, E to Mesa's include
directory, U to the private Command-OS main tree at
components/mesa/pi5/perf/bundle/standards-1219/focus/physical-gl
and B to the command-build root. The earlier trio snapshot lacks U.
Verify sources.sha itself against a07aaf0e165451419f5e3a7c7f30c96abbad3e64b842dae791991e23a1102ba4.
The software reference used libEGL and libGLESv2 from the same ARM64
ANGLE installation as its SwiftShader ICD, with L the library directory.
Keep the generated shader data local.

```bash
set -euo pipefail
(cd "$U" && shasum -a 256 -c sources.sha)
(cd "$G" && shasum -a 256 -c "$SRC/shaders.sha")
cp "$SRC/render.cpp" .
{ echo 'constexpr char vertex[]=R"shader('; cat "$G/light-phong.vert"; echo ')shader";'
  echo 'constexpr char fragment[]=R"shader('; cat "$G/light-phong.frag"; echo ')shader";'; } >shaders.inc
work=$PWD
flags=(-std=c++17 -O2 -Wall -Wextra -Werror -isystem "$E")
c++ "${flags[@]}" -DREFERENCE render.cpp "$L/libEGL.dylib" "$L/libGLESv2.dylib" -o ref
(cd "$L"
 export VK_ICD_FILENAMES="$L/vk_swiftshader_icd.json"
 "$work/ref" >"$work/ref1"
 rc=0
 "$work/ref" corrupt >"$work/negative" 2>&1 || rc=$?
 test "$rc" = 2
 grep 'RENDER_REFUSED .*ideal' "$work/negative"
 "$work/ref" >"$work/ref2")
sed 's/ wall=.*//' ref1 >canonical
sed 's/ wall=.*//' ref2 | cmp - canonical
rustc --edition=2021 -Dwarnings "$SRC/overhead.rs" -o overhead
./overhead "$B/pi-updates" | cmp - "$SRC/overhead.tsv"
rustc --edition=2021 -Dwarnings --test "$SRC/read.rs" -o tests
./tests
rustc --edition=2021 -Dwarnings "$SRC/read.rs" -o reader
./reader software <ref1
./reader software <ref2
if ./reader software <negative 2>/dev/null; then exit 2; fi
```

The software, arithmetic, overhead and reader checks ran locally. For a native ARM64 Linux
SDK use real GLVND development libraries with the same verified guard.

```bash
c++ -std=c++17 -O2 -Wall -Wextra -Werror -DDEVICE -DVOTE_STAMPS=121 \
  -I"$U" -I/usr/include/libdrm render.cpp "$U/probe.cpp" -lGL -lEGL -pthread -o client
```

For the archived cross-build the M3 used Zig 0.17.1, target
`aarch64-linux-gnu.2.36` with C++17, -O2 -g0, Mesa headers and the DRM headers. The build used
`VOTE_STAMPS=121` and the unmodified probe.cpp. Temporary link-only
symbol tables provided the libGL.so.1 and libEGL.so.1 SONAMEs to LLD.
They contain no implementations. They must never be staged or used
as runtime providers. The executable contains unresolved dynamic imports
for the real GLVND libraries. It has no RPATH or RUNPATH. Cross-linking
does not verify the target ABI. The exact private steps are prep, build,
link and audit alongside offline.sha. Only the stripped client is a
device candidate. No cross-build tools, libraries or assets go with it.

## Physical prerequisites

Follow the current Pi owner's queue. Do not reuse boot, clock, path,
thermal or provider pins from earlier runs. Verify the ABI against the
actual providers before launching the test. The [imports](imports.txt)
require libGL.so.1, libEGL.so.1, libc.so.6 and libm.so.6 with glibc
requirements up to 2.34. Separately check actual GLVND selection, Mesa
and Gallium library paths, mapped inodes and hashes. Run unprivileged
and offscreen using the apies01 supervision pattern after independent
review, exposing only the render node. Keep the fan, thermal, memory,
kernel and reset guards, timeout, cleanup and independent postflight.
No desktop changes, loader overrides or altered driver selection in
the control. One executable, no arguments. Do not reuse the old output
hashes or old result parser.

External observations should cover READY and DRAW 121 hash=, each with
a two-second observation window. Confirm the same submitting client and
its render delta, process identity, original environment, 364 successful
reset records and healthy postflight. Use the externally observed ID,
bounding monotonic timestamps in microseconds, render delta in ns and
independently pinned full GL_VERSION including spaces.

```bash
./reader hardware stderr "$ID" "$LO" "$HI" "$DELTA" "$VERSION" <stdout
```

Never accept the summary without the operator evidence. A missing or
non-increasing per-draw counter, unmatched check or parser disagreement
requires review. No automatic retries. Compare private driver builds in
separate processes with matched clocks, temperature, arithmetic mode and
output checks, after a successful control. This cannot measure a swap or
confirm a new glmark2 score.

## Arithmetic replay

Use a fresh working directory. Set OLD to the final trial directory
from the [previous replay](../esfollow22/REPLAY.md). Include its
before/after fixture machinery with the new parent as shown.

```bash
set -euo pipefail
cp "$OLD/binary32.hpp" .
sed 's/namespace binary32/namespace before/g' binary32.hpp >before.hpp
sed -e 's/namespace binary32/namespace nested/g' -e 's/const W s=estimate(t,true);/const W s=::before::Normal<Ops>{op,vertex,compact}.root(t,true);/' binary32.hpp >nested.hpp
patch -F0 -f -p6 < "$SRC/gate.patch"
cp "$SRC/../esfollow22/arithmetic/check.cpp" "$SRC/exceptional.cpp" .
sed 's/for(bool root:{false,true})/for(bool root:{false})/' "$SRC/../esfollow22/arithmetic/graph.cpp" >graph.cpp
for test in check graph exceptional; do
  for opt in '-O3' '-O1 -fsanitize=address,undefined -fno-sanitize-recover=all'; do
    c++ -std=c++20 -ffp-contract=off -Wall -Wextra -Werror -I. \
      -I"$SRC/../throughput22/shader" $opt "$test.cpp" -o replay
    ./replay
  done
done >actual
cmp actual "$SRC/arithmetic.txt"
patch -R -F0 -f -p6 < "$SRC/gate.patch"
cmp "$OLD/binary32.hpp" binary32.hpp
```
