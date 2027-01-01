# How this driver is built

Upstream Mesa, main branch, commit `2054aebe68aaef8082a7126543acfffe1a2b1234`, then the patches of this folder in the order of their numbers:

    git clone https://gitlab.freedesktop.org/mesa/mesa.git && cd mesa
    git checkout 2054aebe68aaef8082a7126543acfffe1a2b1234
    git apply --index /path/to/source/*.patch
    git write-tree        # 411970f09b2d0936fc0917785bf0669a5f88da1e

The tree also holds our Vulkan driver, which is not built here. Some of the changes are based on the work of others, see `AUTHORS.md`. Each patch names the merge requests of Mesa that it is based on.

    export MESA_GIT_SHA1_OVERRIDE=411970f09b
    F="-ffile-prefix-map=$PWD=mesa -ffile-prefix-map=$PWD/build=build -include $PWD/src/util/older_systems.h"
    meson setup build --buildtype=release -Db_ndebug=true -Dbuild-tests=false -Dgallium-drivers=v3d,vc4,softpipe -Dvulkan-drivers= \
      -Dplatforms=x11,wayland -Degl=enabled -Dgbm=enabled -Dgles1=enabled -Dgles2=enabled -Dopengl=true -Dglx=dri -Dglvnd=enabled \
      -Dllvm=disabled -Dgallium-rusticl=false -Dgallium-va=disabled -Dperfetto=false -Dvideo-codecs= -Dvalgrind=disabled -Dlibunwind=disabled \
      -Dlmsensors=disabled -Dspirv-tools=disabled -Ddisplay-info=disabled -Dtools=drm-shim -Dlibdir=lib -Dprefix=/opt/command-os/mesa-command \
      -Dwrap_mode=nodownload "-Dc_args=$F" "-Dcpp_args=$F"
    ninja -C build

Then `strip --strip-unneeded` on the five libraries, and their search path (RUNPATH) set to `$ORIGIN`, for example with `patchelf --set-rpath '$ORIGIN'`. `share/drirc.d/00-mesa-defaults.conf` is `src/util/00-mesa-defaults.conf`, and `share/drirc.d/00-v3d-defaults.conf` is `src/gallium/drivers/v3d/00-v3d-defaults.conf`.

- `src/util/older_systems.h` lets a driver that was built with a newer C library load on Raspberry Pi OS 13.
- `411970f09b` is the version name that the driver shows. It is no upstream commit, but the first ten digits of the number of our source tree. All five libraries are from this one build.

Built on a Raspberry Pi 5 with:

    Meson: 1.10.1
    C compiler for the host machine: cc (gcc 15.2.1 "cc (GCC) 15.2.1 20260209")
    C linker for the host machine: cc ld.bfd 2.46
    C++ compiler for the host machine: c++ (gcc 15.2.1 "c++ (GCC) 15.2.1 20260209")
    C++ linker for the host machine: c++ ld.bfd 2.46

With other tools the files will not be the same byte for byte.
