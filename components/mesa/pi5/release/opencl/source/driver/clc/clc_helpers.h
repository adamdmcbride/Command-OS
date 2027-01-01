/*
 * Copyright © Microsoft Corporation
 * SPDX-License-Identifier: MIT
 *
 * What clc offers besides clc.h, and what its files share.
 */
#ifndef MESA_CLC_HELPERS_H
#define MESA_CLC_HELPERS_H

#include <stdio.h>

#include "clc.h"
#include "clc_log.h"
#include "util/mesa-blake3.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Version of SPIRV-Tools, as "v2025.1 ...". */
const char *
clc_spirv_tools_version(void);

bool
clc_validate_spirv(const struct clc_binary *spirv, const struct clc_logger *logger,
                   const struct clc_validator_options *options);

void
clc_dump_spirv(const struct clc_binary *spirv, FILE *f);

/* Whether clc_compile_c_to_spirv() can work at all. */
bool
clc_has_compiler(void);

/* Adds the versions of clang, LLVM and the translator, for the keys of a cache. Returns false if
 * they cannot be told.
 */
bool
clc_hash_compiler(blake3_hasher *ctx);

#ifdef __cplusplus
}
#endif

#endif
