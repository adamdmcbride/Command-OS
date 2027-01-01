# SPDX-License-Identifier: MIT

# The device-independent half needs neither NIR nor LLVM headers. The compiler for OpenCL C is a
# library of its own (../../targets/opencl), which is opened with the first program that needs it.
subdir('clc')

libgallium_opencl = static_library(
  'gallium_opencl',
  files(
    'cache.cpp',
    'command_buffer.cpp',
    'compile.cpp',
    'device.cpp',
    'dispatch.cpp',
    'external.cpp',
    'gl.cpp',
    'image.cpp',
    'kernel.cpp',
    'loader.cpp',
    'memory.cpp',
    'nir_generic.cpp',
    'nir_passes.c',
    'platform.cpp',
    'program.cpp',
    'queue.cpp',
    'semaphore.cpp',
    'svm.cpp',
  ),
  spirv_info_h, sha1_h,
  gnu_symbol_visibility : 'hidden',
  include_directories : [
    inc_gallium,
    inc_gallium_aux,
    inc_include,
    inc_src,
  ],
  c_args : [
    '-DCL_TARGET_OPENCL_VERSION=310',
    cc.get_supported_arguments('-Wno-missing-prototypes'),
  ],
  cpp_args : [
    # Clang has the functions of cl_khr_kernel_clock since version 19.
    '-DCLC_KERNEL_CLOCK=' + (dep_llvm.version().version_compare('>= 19') ? '1' : '0'),
  ],
  override_options : ['cpp_std=c++17', 'cpp_rtti=false'],
  dependencies : [
    idep_opencl_clc,
    idep_mesautil,
    idep_nir,
    idep_vtn,
    dep_dl,
    dep_valgrind,
  ],
)
