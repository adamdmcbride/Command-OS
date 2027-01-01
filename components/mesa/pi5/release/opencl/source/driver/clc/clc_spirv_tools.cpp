/*
 * Copyright © Microsoft Corporation
 * SPDX-License-Identifier: MIT
 *
 * What clc leaves to SPIRV-Tools: linking, validation and printing of SPIR-V modules.
 */
#include <string>
#include <vector>

#include <spirv-tools/libspirv.hpp>
#include <spirv-tools/linker.hpp>

#include "clc_helpers.h"

static constexpr spv_target_env environment = SPV_ENV_UNIVERSAL_1_6;

static spvtools::MessageConsumer
messages(const clc_logger *log)
{
   return [log](spv_message_level_t level, const char *source, const spv_position_t &at, const char *text) {
      if (level == SPV_MSG_INFO || level == SPV_MSG_DEBUG)
         return;
      const auto to = !log ? nullptr : level == SPV_MSG_WARNING ? log->warning : log->error;
      if (to)
         clc_log(to, log->priv, "(file=%s,line=%zu,column=%zu,index=%zu): %s\n", source ? source : "input",
                 at.line, at.column, at.index, text);
   };
}

const char *
clc_spirv_tools_version(void)
{
   return spvSoftwareVersionString();
}

bool
clc_link_spirv(const clc_linker_args *args, const clc_logger *log, clc_binary *out)
{
   constexpr size_t header = 5 * 4;
   std::vector<const uint32_t *> data;
   std::vector<size_t> words;
   for (unsigned i = 0; i < args->num_in_objs; i++) {
      const clc_binary &b = *args->in_objs[i];
      /* The linker looks at the header before it looks at the size. */
      if (b.size < header || b.size % 4) {
         clc_error(log, "Module %u is not SPIR-V.\n", i + 1);
         return false;
      }
      data.push_back(static_cast<const uint32_t *>(b.data));
      words.push_back(b.size / 4);
   }

   spvtools::Context context(environment);
   context.SetMessageConsumer(messages(log));
   spvtools::LinkerOptions o;
   o.SetCreateLibrary(args->create_library);
   o.SetAllowPartialLinkage(args->create_library);
   o.SetUseHighestVersion(true);
   /* LLVM does not know what a pointer points to, so two modules can disagree about it. */
   o.SetAllowPtrTypeMismatch(true);
   std::vector<uint32_t> result;
   if (spvtools::Link(context, data.data(), words.data(), data.size(), &result, o) != SPV_SUCCESS)
      return false;

   const size_t size = result.size() * 4;
   void *mem = malloc(size);
   if (!mem)
      return false;
   *out = {memcpy(mem, result.data(), size), size};
   if (clc_debug("dump_spirv"))
      clc_dump_spirv(out, stdout);
   return true;
}

/* SPIRV-Tools refuses the operand Lod of OpImageWrite, which is how OpenCL writes to a level of an image
 * (cl_khr_mipmap_image_writes; the environment specification allows it). A copy for the validator without that
 * operand, or nothing if there is none.
 */
static std::vector<uint32_t>
without_write_levels(const uint32_t *w, size_t n)
{
   constexpr uint32_t OpNop = 0, OpImageWrite = 99, Lod = 2, header = 5;
   std::vector<uint32_t> copy;
   for (size_t i = header; i < n && w[i] >> 16; i += w[i] >> 16) {
      if (w[i] != (6u << 16 | OpImageWrite) || n - i < 6 || w[i + 4] != Lod)
         continue;
      if (copy.empty())
         copy.assign(w, w + n);
      copy[i] = 4u << 16 | OpImageWrite;
      copy[i + 4] = copy[i + 5] = 1u << 16 | OpNop;
   }
   return copy;
}

bool
clc_validate_spirv(const clc_binary *in, const clc_logger *log, const clc_validator_options *limits)
{
   if (in->size % 4) {
      clc_error(log, "The size of a SPIR-V module is a multiple of four.\n");
      return false;
   }
   spvtools::SpirvTools tools(environment);
   tools.SetMessageConsumer(messages(log));
   spvtools::ValidatorOptions o;
   if (limits)
      o.SetUniversalLimit(spv_validator_limit_max_function_args, limits->limit_max_function_arg);
   const auto *w = static_cast<const uint32_t *>(in->data);
   const std::vector<uint32_t> plain = without_write_levels(w, in->size / 4);
   return tools.Validate(plain.empty() ? w : plain.data(), in->size / 4, o);
}

void
clc_dump_spirv(const clc_binary *in, FILE *f)
{
   std::string text;
   spvtools::SpirvTools tools(environment);
   tools.Disassemble(static_cast<const uint32_t *>(in->data), in->size / 4, &text,
                     SPV_BINARY_TO_TEXT_OPTION_INDENT | SPV_BINARY_TO_TEXT_OPTION_FRIENDLY_NAMES);
   fwrite(text.data(), 1, text.size(), f);
}
