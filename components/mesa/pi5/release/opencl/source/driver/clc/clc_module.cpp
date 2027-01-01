/*
 * SPDX-License-Identifier: MIT
 *
 * The side of the library with LLVM.
 */
#include "clc_module.h"

extern "C" __attribute__((visibility("default"))) const clc_module gallium_opencl_compiler = {
   CLC_MODULE_BUILD, clc_compile_c_to_spirv, clc_hash_compiler};
