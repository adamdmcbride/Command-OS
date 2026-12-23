# Offline replay

Run the following Bash block from esfollow22, in the usual quiet build
queue. Point B at the command-build directory, S at the supplementary
Mesa src directory pinned by the earlier throughput22 replay and D at
Command-OS/components/mesa/pi5/perf/fps-suite. Use the Apple Silicon
toolchain and Mesa's Python environment from that replay. No renderer
is involved. Only test header copies have their estimate function
replaced. Keep the generated folder outside the checkout.

```bash
set -euo pipefail
Q=$PWD
R=$(cd ../throughput22 && pwd)
work=$(mktemp -d)
cd "$work"
(cd "$S" && shasum -a 256 -c "$R/mesa.sha")
mkdir -p hdr/util/format
N="$S/compiler/nir"
python3 -B "$S/util/format/u_format_table.py" "$S/util/format/u_format.yaml" --enums >hdr/util/format/u_format_gen.h
python3 -B "$S/compiler/builtin_types_h.py" hdr/builtin_types.h
python3 -B "$N/nir_opcodes_h.py" >hdr/nir_opcodes.h
python3 -B "$N/nir_intrinsics_h.py" --out hdr/nir_intrinsics.h
python3 -B "$N/nir_intrinsics_indices_h.py" --out hdr/nir_intrinsics_indices.h
hdr=("@$R/darwin.rsp" -isystem hdr -isystem hdr/util/format -isystem "$S/../include" -isystem "$S" -isystem "$S/gallium/include" -isystem "$N")
cp -R "$R/shader/base" base
(cd base && patch -F0 -p6 < "$R/shader/square.patch")
cp -R base clamped
(cd clamped && patch -F0 -p6 < "$Q/arithmetic/clamped.patch")
cp -R clamped packed
(cd packed && patch -F0 -p6 < "$Q/arithmetic/packed.patch")
cp -R packed trial
(cd trial && patch -F0 -p6 < "$Q/arithmetic/paired.patch")
shasum -a 256 -c "$Q/arithmetic/expected.sha"
cp -R trial reverse
for name in paired packed clamped; do
  (cd reverse && patch -F0 -R -p6 < "$Q/arithmetic/$name.patch")
done
diff -r base reverse
cp "$R/shader/"{reference.hpp,matcher.cpp,validate.cpp} .
cp "$Q/arithmetic/"*.cpp .
sed -n '1608,1613p' "$N/nir.c" >load.inc
sed -n '38,175p' trial/binary32_nir.hpp >range.inc
sed -n '/^struct Stats {/,/^};/p' trial/binary32_nir.hpp >stats.inc
sed 's/namespace binary32/namespace before/g' base/binary32.hpp >before.hpp
sed -e 's/namespace binary32/namespace nested/g' -e 's/const W s=estimate(t,true);/const W s=::before::Normal<Ops>{op,vertex,compact}.root(t,true);/' base/binary32.hpp >nested.hpp
for arm in base trial; do
  ns=injected
  if [ "$arm" = base ]; then ns=previous_seed; fi
  sed -e "s/namespace binary32/namespace $ns/g" -e '/^inline uint32_t estimate(/,/^}/c\
inline uint32_t raw;\
inline uint32_t estimate(uint32_t,bool){return raw;}
' "$arm/binary32.hpp" > "$ns.hpp"
done
flags=(-std=c++20 -ffp-contract=off -Wall -Wextra -Werror -Itrial)
san=(-O1 -fsanitize=address,undefined -fno-sanitize-recover=all)
for file in scope check matcher validate graph; do
  c++ "${flags[@]}" -O3 "${hdr[@]}" "$file.cpp" -o "$file"
  ./"$file"
  c++ "${flags[@]}" "${san[@]}" "${hdr[@]}" "$file.cpp" -o "$file-san"
  ./"$file-san"
done >arithmetic.txt
c++ "${flags[@]}" -O3 envelope.cpp -o envelope
./envelope >>arithmetic.txt
cmp arithmetic.txt "$Q/arithmetic/results.txt"
mkdir -p src/gallium/frontends/dri
H=src/gallium/frontends/dri/loader_dri3_helper.c
cp "$S/gallium/frontends/dri/loader_dri3_helper.c" "$H"
patch -F0 -p1 < "$D/dri3/tile.patch"
cp "$H" tiled
patch -F0 -p1 < "$Q/tile/checked.patch"
cp "$H" reviewed
patch -F0 -R -p1 < "$Q/tile/checked.patch"
cmp "$H" tiled
patch -F0 -p1 < "$Q/tile/checked.patch"
cmp "$H" reviewed
SRC="$Q/tile"
MESA="$PWD"
mkdir -p include
ln -s "$S/../include/drm-uapi" include/drm-uapi
sed -n '/^```sh$/,/^```$/ { /^```/!p; }' "$SRC/README.md" >tile-test
bash -eu -c 'SRC=$1; MESA=$2; . ./tile-test' bash "$SRC" "$MESA" >tile.txt
cmp tile.txt "$Q/tile/results.txt"
rustc --edition=2021 -Dwarnings --test "$Q/display/paired.rs" -o tests
./tests
rustc --edition=2021 -Dwarnings "$Q/display/paired.rs" -o paired
./paired historical "$B/pi-updates" >historical.tsv
cmp historical.tsv "$Q/display/historical.tsv"
echo ES_REPLAY_PASS
```
