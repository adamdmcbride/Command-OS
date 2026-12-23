# VC4 display pitch guard for the r28 family

The earlier [scanout experiment](../../hw/kernel/README.md) proposes
several interpretations of the pitch field. The source used for the
boardup4 build already includes this experimental path. A scanout
setting must fit in the actual register regardless of its interpretation.

The r28 field in vc4_regs.h is 17 bits. VC4_SET_FIELD warns if the value
does not fit, then masks it. At 1080 lines mode 3 computes 138240, which
would become 7168. The [patch](pitch.patch) moves the choice into a
checked helper, widens the multiplication and returns -EINVAL before
programming a zero, invalid or oversized pitch. The normal mode 0 is
unchanged for valid heights. Nothing selects a new mode.

| Size | UIF column lines | Mode 0 | Mode 1 | Mode 2 | Mode 3 |
|---|---:|---:|---:|---:|---:|
| 1280×720 | 720 | 720 | 90 | 5120 | 92160 |
| 1920×1080 | 1080 | 1080 | 135 | 7680 | Reject |
| 3840×2160 | 2160 | 2160 | 270 | 15360 | Reject |

These are layout and representability results for 32-bit RGB surfaces
with width times four bytes per row. They do not identify the correct
encoding or prove direct scanout. The current physical setting was not
read, and the guard has no demonstrated FPS effect.

## Reproduction

The base r28 vc4_plane.c digest is
`3bda87578d916036c680c642509732db63e721b5e1217ff31667679485e87c7c`.
vc4_regs.h is
`550f2517ce8371ab9c4cfb065f699667e0c3c4079d5715a5be6f5abfa3214964`.
Both checked on the M5 Linux ARM64 builder. Use a fresh copy of r28
with the boardup4 changes, these two exact files, and a matching
configured out-of-tree build. Set SRC to this directory.

```sh
set -eu
c=drivers/gpu/drm/vc4/vc4_plane.c
obj=drivers/gpu/drm/vc4/vc4_plane.o
compile_plane() {
    make -s O="$OUT" ARCH=arm64 LLVM=-19 KCFLAGS=-mtune=cortex-a76 -j4 "$obj"
}
compile_plane
cp "$OUT/$obj" "$OUT/before.o"
patch --batch --fuzz=0 -p1 < "$SRC/pitch.patch"
sed -n '/^static u32 vc6_uif_/,/^}/p' "$c" > "$OUT/model.inc"
c++ -std=c++17 -O2 -Wall -Wextra -Werror -I"$OUT" "$SRC/pitch.cpp" -o "$OUT/test_pitch"
"$OUT/test_pitch"
compile_plane
if cmp -s "$OUT/before.o" "$OUT/$obj"; then exit 1; fi
patch -R --batch --fuzz=0 -p1 < "$SRC/pitch.patch"
compile_plane
cmp "$OUT/before.o" "$OUT/$obj"
```

The C++ test runs the actual extracted helpers. It compares heights
1 through 16384 with a second implementation of the 4-byte V3D UIF
padding rules, including XOR exclusions. Across the tested range
3072 heights require XOR and another 12480 overflow in mode 3.
The first local model missed the top padding at 27 through 31 block
rows, which the mismatch test caught. The corrected replay passed
540685 checks, including invalid modes, 32-bit wrap and the 17-bit
boundary.

On M5 under command-build/pi-kernel-r27/pitch21.02Dansyy, test1 stopped
on an incorrect guest script path before executing. test2.log SHA-256
`e4fb3b6194ec85ad300c9ee939bb162d865fca2616afa44e31461e5e7d22e403`
records the checked boardup4 config, 540685 checks and exact reversal.
The kernel build reported nonfatal missing rustfmt warnings. The object
changed from 4c0401a9 to 93d71f01 and returned byte-for-byte to 4c0401a9.
The temporary tree was removed. No kernel image was created or deployed.

## Performance question still open

The [paired ES timing](../lift/PAIRED.md) samples include roughly 240 ms
of KWin rendering per second. A successful nested X11 tiled back-buffer
allocation cannot identify the framebuffers on the physical display.
Compare the active framebuffer formats and modifiers and per-process
render time under the same normal displays before attributing that cost.
Keep scanout mode experiments outside scored runs. Do not force mode 3.
