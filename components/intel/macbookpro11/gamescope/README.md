# MacBookPro11,1 Gamescope trial

The [Valve SteamOS 3.9 archive](https://steamdeck-packages.steamos.cloud/archlinux-mirror/sources/jupiter-3.9/gamescope-3.16.30.2-2.src.tar.gz) for the installed
3.16.30.2-2 package has SHA-256
`1be9722de0fdc971a955da29c62fd1aa3d94f9381ecc6fdab2dcd7479342dbe6`.
Its tag resolves to `aa1b5879624dcc26efc21f57229ccca8e7809ae7`. The
sleep change requested by PKGBUILD is already present as `3dbe583d`.
The reverse check of the diff of `a962a4dc` succeeded. Do not apply it twice.

The Pi's 0003 depends on Anatase's extra transfer-source retry. The
Valve tree has a different loop. [The Intel patch](0001-linear-modifier-fallback.patch)
preserves exportable modifiers in display order. When the list is empty
or unusable, it tries linear unless already queried. A hard Vulkan error or
a failed last choice returns failure before a zero-count image request.
No assertion on this path is needed in a release build. Actual scanout
still depends on KMS and the driver accepting the allocation.

## Offline checks on 21 December

In a disposable unpacked Valve tree run the following with an absolute
Command OS checkout in OS and a private temporary output directory in OUT.

```sh
set -eu
echo '0ff3d5b3466e675f6f21236a3605d478066abbe70c5bdf4d48f95bdee0b16003  src/rendervulkan.cpp' | sha256sum -c -
patch=$OS/components/intel/macbookpro11/gamescope/0001-linear-modifier-fallback.patch
git apply --check "$patch"
git apply "$patch"
echo '0d17361e0e5562a2a614f2918bb39d66b765c30b01df11bbf9a2c1a60fc1c655  src/rendervulkan.cpp' | sha256sum -c -
sed -n '/uint64_t linear = DRM_FORMAT_MOD_LINEAR;/,/^[[:space:]]*modifierListInfo = {/ { /modifierListInfo = {/!p; }' src/rendervulkan.cpp > "$OUT/modifier-selection.inc"
test "$(grep -c 'uint64_t linear' "$OUT/modifier-selection.inc")" = 1
c++ -std=c++20 -O2 -I"$OUT" $(pkg-config --cflags libdrm vulkan) \
  "$OS/components/gaming/pi5/gamescope/tests/scanout.cpp" -o "$OUT/scanout"
"$OUT/scanout"
```

Repeat the extraction and compile with `-DANATASE` on the Pi source after
0001, 0002 and 0003. The [fixture](../../../gaming/pi5/gamescope/tests/scanout.cpp)
compiles the real selection block against synthetic format queries. Static
x86-64 under QEMU passed 13 cases. ARM64 passed 14 including the transfer
retry. These tests do not create Vulkan images.

The private cross-build used GCC 14, the package's pinned wlroots, libliftoff,
stb and glm, ReShade `696b14cd`, SPIRV-Headers `d790ced7`, and the ARM
builder's SteamOS development headers and native shader tools. Link against
the read-only x86-64 SteamOS 3.9.8 build 20261208.2 sysroot. Using the
cross compiler's older glibc first failed on versioned glibc 2.43 symbols.
Using the target sysroot resolved them. Meson used release, nodownload,
prefix /usr, with PipeWire capture, benchmarks, tests, OpenVR and the WSI
layer disabled. No library paths are embedded.

The resulting ELF SHA-256 is
`17a2ecd4cfcd0629b41456892abcead8985c6cf2c1b9eafa0f5d2960eff4f0de`.
The target loader resolved dependencies and `--help` exited successfully
under QEMU. This mixed development environment is for offline testing.
Rebuild with matched x86-64 headers before rollout. Keep the stock
compositor selected until a private DRM launch and return have been verified.
The physical HSW14 Big Picture test used the stock binary nested on Wayland.
