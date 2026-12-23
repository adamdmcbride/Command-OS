# Recheck on Apple Silicon

These commands use a private scratch directory, the local Mesa source at
`34ca3df8d28032be40f5f6ff37053dc8e1cb340f` and its own header generators.
Set S to its absolute src directory. Use a Python interpreter with Mako and
PyYAML for Mesa code generation. Use the ordinary quiet and build queue.
No GPU or display is involved. Run in Bash from this directory.

```bash
set -euo pipefail
R=$PWD
(cd "$S"; shasum -a 256 -c "$R/mesa.sha")
work=$(mktemp -d)
cd "$work"
mkdir -p hdr/util/format
N="$S/compiler/nir"
python3 -B "$S/util/format/u_format_table.py" "$S/util/format/u_format.yaml" --enums >hdr/util/format/u_format_gen.h
python3 -B "$S/compiler/builtin_types_h.py" hdr/builtin_types.h
python3 -B "$N/nir_opcodes_h.py" >hdr/nir_opcodes.h
python3 -B "$N/nir_intrinsics_h.py" --out hdr/nir_intrinsics.h
python3 -B "$N/nir_intrinsics_indices_h.py" --out hdr/nir_intrinsics_indices.h
hdr=("@$R/darwin.rsp" -isystem hdr -isystem hdr/util/format -isystem "$S/../include" -isystem "$S" -isystem "$S/gallium/include" -isystem "$N")
flags=(-std=c++20 -Wall -Wextra -Werror -ffp-contract=off)
san=(-O1 -fsanitize=address,undefined -fno-sanitize-recover=all)
cp "$S/broadcom/compiler/vir_register_allocate.c" virgin.c
echo '56f240baa8f1b2b32e66572280bd0a3c8b02f1f47e8ae4fe17e0700e178ef7ae  virgin.c' | shasum -a 256 -c -
sed -n '685,689p' virgin.c | cmp - "$R/allocator/predicate.inc"
sed -n '1674,1690p' virgin.c | cmp - "$R/allocator/original.inc"
patch -F0 virgin.c < "$R/allocator/allocate.patch"
sed -n '696,787p' virgin.c | cmp - "$R/allocator/trim.inc"
sed -n '790,815p' virgin.c | cmp - "$R/allocator/dispatch.inc"
patch -R -F0 virgin.c < "$R/allocator/allocate.patch"
cmp virgin.c "$S/broadcom/compiler/vir_register_allocate.c"
for obj in ralloc register_allocate; do
  cc -std=c11 -O3 "${hdr[@]}" -c "$S/util/$obj.c" -o "$obj.o"
done
c++ "${flags[@]}" -O3 "${hdr[@]}" -DMESA_GRAPH -Wl,-dead_strip "$R/allocator/replay.cpp" register_allocate.o ralloc.o -o graph
./graph "$R/allocator/compute.vir" > graph.tsv
tail -2 graph.tsv | cmp - <(tail -2 "$R/allocator/graph1.tsv")
c++ "${flags[@]}" "${san[@]}" "$R/allocator/replay.cpp" -o checked
./checked "$R/allocator/compute.vir" > san.tsv
tail -1 san.tsv | cmp - <(tail -1 "$R/allocator/san.tsv")
cp "$R/shader/base/"*.hpp .
patch -F0 -p6 < "$R/shader/square.patch"
sed -n '1608,1613p' "$N/nir.c" >load.inc
sed -n '38,175p' binary32_nir.hpp >range.inc
for test in matcher validate cost; do
  c++ "${flags[@]}" -O3 -I. "${hdr[@]}" "$R/shader/$test.cpp" -o "$test"
  ./"$test"
  c++ "${flags[@]}" "${san[@]}" -I. "${hdr[@]}" "$R/shader/$test.cpp" -o "$test-san"
  ./"$test-san"
done > results
cmp results "$R/shader/verification.txt"
patch -R -F0 -p6 < "$R/shader/square.patch"
for file in binary32.hpp binary32_nir.hpp; do cmp "$file" "$R/shader/base/$file"; done
echo REPLAY_OK
```

The digest-only timing variant replaces the sanitizer flags on the
second allocator build with `-O3`. Keep assertions enabled. Run each timed
binary three times. Ignore absolute sanitizer timings. The published
graph measurements use fresh interference graphs with one 64-register
class, per-node assignment, edge insertion and release. Actual coloring
is compared separately outside the measured section. The candidate
scanner uses ARM64 NEON. A platform without it takes the original loop.
