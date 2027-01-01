# Building it yourself

The patches apply to upstream Mesa, commit `2054aebe68aaef8082a7126543acfffe1a2b1234` (main, 11 December 2026).

    git clone https://gitlab.freedesktop.org/mesa/mesa.git && cd mesa
    git checkout 2054aebe68aaef8082a7126543acfffe1a2b1234
    for p in /path/to/source/*.patch; do git apply --whitespace=nowarn "$p" || break; done
    git add -A && git write-tree      # must print 3ce03d670d59139ba95178975087f57796f431e8

The first nine patches are the source that our OpenGL package shares, one patch for each part of Mesa: `0001` the shader compiler of the chip, `0002` Vulkan, `0003` other parts for the chip, `0004` the OpenGL driver, `0005` the shared compiler, `0006` OpenGL, `0007` windows, `0008` helpers, `0009` the rest. `0010` is only for Vulkan and changes 27 files. They go on in this order. The patches also hold work of others, see `AUTHORS.md`. The OpenGL driver does not go into the Vulkan library.

`debian13/` holds what makes the file loadable on Debian 13 and Raspberry Pi OS 13 although the machine that built it is newer: the Wayland client headers of Debian 13 (MIT licence, see `wayland-copyright`), a file that lets the newer wayland-scanner of the machine work with them (its output for Mesa is the same as that of 1.23.1), and a file that hides xcb-keysyms. If you build for your own system only, leave out the `PKG_CONFIG_PATH` line.

    export PKG_CONFIG_PATH=/path/to/source/debian13
    export MESA_GIT_SHA1_OVERRIDE=3ce03d670d SOURCE_DATE_EPOCH=1798329600
    meson setup build --buildtype=release -Db_ndebug=true -Dbuild-tests=false -Dgallium-drivers= -Dvulkan-drivers=broadcom \
      -Dplatforms=x11,wayland -Degl=disabled -Dgbm=disabled -Dgles1=disabled -Dgles2=disabled -Dopengl=false -Dglx=disabled -Dglvnd=disabled \
      -Dllvm=disabled -Dgallium-rusticl=false -Dperfetto=false -Dvideo-codecs= -Dspirv-tools=disabled -Ddisplay-info=enabled -Dlibdir=lib -Dprefix=/usr -Dwrap_mode=nodownload \
      "-Dc_args=-ffile-prefix-map=$PWD=mesa -ffile-prefix-map=$PWD/build=build" "-Dcpp_args=-ffile-prefix-map=$PWD=mesa -ffile-prefix-map=$PWD/build=build"
    ninja -C build src/broadcom/vulkan/libvulkan_broadcom.so

`3ce03d670d` is the version name the driver shows: the first 10 digits of the number that `git write-tree` prints. It is not a commit of Mesa. Before packing, git counted that number from the patches here, and it is the source that the library was built from.

The library in this package was built on a Raspberry Pi 5 with gcc 15.2.1, binutils 2.46, Meson 1.10.1 and Python 3.14.3. With other tools the file will not be the same byte for byte. wayland-protocols must be 1.50 or newer; the headers of libdisplay-info 0.2 or 0.3 are needed to build.

`debian13/symbols.txt` lists what the libraries of Debian 13 offer, `debian13/sources.txt` the packages it comes from. Every function the library needs is in it.
