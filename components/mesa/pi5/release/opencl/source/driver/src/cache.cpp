/*
 * Copyright 2022 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * The disk cache for compiled OpenCL C. Ported from rusticl core/program.rs and
 * mesa/util/disk_cache.rs.
 */
#include "kernel.h"

#include "compiler/clc/clc_helpers.h"
#include "util/disk_cache.h"
#include "util/hex.h"

disk_cache *
compiler_cache()
{
   /* An update of this library or of a compiler library makes old entries useless. */
   static disk_cache *cache = []() -> disk_cache * {
      blake3_hasher ctx;
      _mesa_blake3_init(&ctx);
      if (!disk_cache_get_function_identifier(reinterpret_cast<void *>(compiler_cache), &ctx) ||
          !clc_hash_compiler(&ctx))
         return nullptr;
      unsigned char hash[BLAKE3_KEY_LEN];
      char id[BLAKE3_HEX_LEN];
      _mesa_blake3_final(&ctx, hash);
      mesa_bytes_to_hex(id, hash, sizeof(hash));
      return disk_cache_create("gallium_opencl", id, 0);
   }();
   return cache;
}
