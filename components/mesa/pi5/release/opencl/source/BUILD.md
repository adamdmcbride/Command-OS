# Building it yourself

Upstream Mesa, main branch, commit `2054aebe68aaef8082a7126543acfffe1a2b1234`, then the patches of this folder in the order of their numbers. The first nine are the same in our OpenGL and Vulkan packages and hold all our changes to Mesa, the OpenCL driver included, and our OpenGL and Vulkan drivers, which are not built here. The tenth is for this package only.

    git clone https://gitlab.freedesktop.org/mesa/mesa.git && cd mesa
    git checkout 2054aebe68aaef8082a7126543acfffe1a2b1234
    git apply --index --whitespace=nowarn /path/to/source/*.patch
    git write-tree      # must print 7fe53d4e43901c08611bf4cf63254930c771156a

`driver/` has the driver's own files once more, to read. The build does not need them.

Debian 13 needs: gcc 14, meson, ninja, python3-mako, python3-yaml, bison, flex, glslang-tools, llvm-19-dev, libclang-19-dev, libclang-cpp19-dev, libllvmspirvlib-19-dev, libclc-19-dev, spirv-tools, spirv-headers, libdrm-dev, zlib1g-dev, libzstd-dev, libudev-dev.

    meson setup build --buildtype=release -Dgallium-drivers=v3d -Dvulkan-drivers= -Dplatforms= -Degl=disabled -Dgbm=disabled -Dglx=disabled -Dgles1=disabled -Dgles2=disabled \
      -Dllvm=enabled -Dshared-llvm=enabled -Ddraw-use-llvm=false -Dspirv-tools=enabled -Dstatic-libclc=spirv,spirv64 -Dgallium-va=disabled -Dexpat=disabled -Dxmlconfig=disabled -Dvideo-codecs= -Dwrap_mode=nodownload -Dmesa-clc-bundle-headers=enabled -Dgallium-opencl=true -Dgallium-rusticl=false
    ninja -C build && DESTDIR=/tmp/cl meson install -C build --no-rebuild

Take the two libraries from the installed folder, not from the build folder: only there does the compiler library look for LLVM beside itself. `pack.sh LIBRARY COMPILER FOLDER` collects them with the libraries of LLVM. The LLVM libraries in this package are Debian's own files without debugging symbols.
