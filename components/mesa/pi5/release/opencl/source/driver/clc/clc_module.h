/*
 * SPDX-License-Identifier: MIT
 *
 * The compiler for OpenCL C is a library of its own, because LLVM costs every program that only asks
 * for the devices its start. This is what the two sides know of each other.
 */
#ifndef CLC_MODULE_H
#define CLC_MODULE_H

#include "clc_helpers.h"

struct clc_module {
   /* both sides are built together: this has to be the same text on both */
   const char *build;
   bool (*compile)(const clc_compile_args *args, const clc_logger *log, clc_binary *out, struct set *dependencies);
   bool (*hash)(blake3_hasher *ctx);
};

#define CLC_MODULE_BUILD PACKAGE_VERSION " 1"

#endif
