# Optional Mesa 27 graphics packages

Follow the [clean build guide](README.md) with a fresh cache. The public
build compiles Mesa 26.3.2 from the pinned source archive and needs no
prebuilt Command driver. Leave `COMMAND_REQUIRE_MESA27` unset.

The builder also recognizes two experimental packages. They are excluded
from this source release. If a matching file is present in the target cache,
the builder verifies its digest and uses it for system graphics. A digest
mismatch stops the build. Use a separate cache to return to Mesa 26.3.2.

| Target | Optional file | Graphics |
| --- | --- | --- |
| pi5 | command-mesa-pi5.tar.gz | ARM64 V3D, VC4 and V3DV |
| intel | command-mesa-intel.tar.gz | Crocus and HasVK for x86-64 and i686 |

The [builder](provider.hpp) checks the compressed SHA-256 before unpacking.
Both package trees have lib and share directories. The Intel package adds
lib32. The Pi payload comes from the 8bb810b789f5 prefix archive with input
SHA-256 `71f33b563aced6eb6d2fb552aac996917d99ce53bde247319364b0e039f6cc07`.
Its versioned top directory was stripped and the Broadcom ICD was renamed
to broadcom_icd.json. Intel comes from the Joint V archive with input SHA-256
`cb0955a6ee7600c7c98fe41cd612511ef87a791a6c99aaed1e56a467bc527b88`.
Only the two library trees without pkgconfig and the two vendor records
were retained. lib64 became lib. Neither package contains user profiles,
Steam, game data, boot firmware or device credentials.

The system provider lives under /opt/command-os/graphics. The receipt
provider.sha256 identifies the input archive. A fixed-width update corrects
the GBM backend directory for each ABI. Vulkan uses an absolute Broadcom
library on Pi and an architecture-neutral soname on Intel. Duplicate vendor
records for the target GPU move to graphics/original. The normal loader
cache supplies the dependencies. The OpenGL and EGL libraries and GPU
drivers remain byte-identical to the package. Intel's original SteamOS
Gamescope layer is checked separately. The Pi uses its existing cooling
and clock policy. The Mac's Intel power service and frequency settings
are not installed on Pi.

## Verification

Run the [layout tests](README.md#checks-that-do-not-require-a-boot) and,
with both archives together in one directory, stage the real libraries.

```bash
g++ -std=c++20 -O2 -Wall -Wextra -Werror builder/clean/provider-test.cpp -o "$work/test-providers"
"$work/test-providers" "$packages" "$work/staged-providers"
```

On 22 December 2026, the ARM64 Debian guest ran the disk tests, refused
unverified inputs, and staged both archives. A fresh loader cache resolved
all six Mesa entry points as UID 1000 with an empty graphics environment
for each of ARM64, amd64 and i686. The last two used QEMU user emulation
and the package-only --mesa-only option. The Debian fixture lacks Valve's
Gamescope WSI. The normal image build still requires that layer on Intel.
The first emulation exposed an ELF rewrite that lost i686 EGL and GLX
cache entries. Removing the rewrite and repeating the test fixed discovery.

The Pi session units select OpenGL for Qt Quick. Earlier [physical Pi
checks](../../components/mesa/pi5/khronos/CHECKS-1221.md) and the
[HSW14 deployment](../../components/intel/macbookpro11/hsw14/README.md)
used existing installations. The new disk images still need a full build,
native boot, KDE panel, portal, Omarchy and Steam smoke tests. Driver
selection alone does not establish graphics conformance.
