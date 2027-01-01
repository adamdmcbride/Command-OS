/*
 * Copyright 2012-2016 Francisco Jerez
 * Copyright 2012-2016 Advanced Micro Devices, Inc.
 * Copyright 2014-2016 Jan Vesely
 * Copyright 2014-2015 Serge Martin
 * Copyright 2015 Zoltan Gilian
 * Copyright © Microsoft Corporation
 * SPDX-License-Identifier: MIT
 *
 * OpenCL C to SPIR-V: clang makes LLVM IR, the translator of Khronos makes SPIR-V of it. The only
 * file of clc that needs LLVM (19 or later).
 */
#include <iterator>
#include <sstream>
#include <string>

#include <clang/Basic/TargetInfo.h>
#include <clang/Basic/Version.h>
#include <clang/CodeGen/CodeGenAction.h>
#include <clang/Config/config.h>
#include <clang/Driver/Driver.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/TextDiagnosticPrinter.h>
#include <clang/Frontend/Utils.h>
#include <clang/Lex/PreprocessorOptions.h>
#include <llvm-c/Core.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/DiagnosticPrinter.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/Path.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <llvm/Support/raw_ostream.h>
#include <LLVMSPIRVLib/LLVMSPIRVLib.h>
#if LLVM_VERSION_MAJOR >= 22
#include <clang/Options/OptionUtils.h>
#endif

/* After LLVM, which has names that are macros of ours. */
#include <dlfcn.h>
#include "util/disk_cache.h"
#include "util/ralloc.h"
#include "util/set.h"
#include "util/u_dl.h"

#ifdef USE_STATIC_OPENCL_C_H
#include "opencl-c-base.h.h"
#include "opencl-c.h.h"
#endif

#include "clc_helpers.h"

namespace {

using Features = clc_optional_features;
using llvm::MemoryBuffer;
using llvm::StringRef;

/* What a feature adds: "+name" is an extension that clang knows, anything else a macro. */
constexpr struct {
   bool Features::*feature;
   const char *adds;
} additions[] = {
   /* seq_cst implies acq_rel (OpenCL C 3.0, 6.15.12.3) */
   {&Features::atomic_order_seq_cst, "+__opencl_c_atomic_order_acq_rel"},
   {&Features::atomic_order_seq_cst, "+__opencl_c_atomic_order_seq_cst"},
   {&Features::atomic_scope_device, "+__opencl_c_atomic_scope_device"},
   /* opencl-c-base.h defines it only for __SPIR__, which is undefined below */
   {&Features::atomic_scope_device, "__opencl_c_atomic_scope_device=1"},
   {&Features::atomic_fp32_add, "cl_ext_float_atomics=1"},
   {&Features::atomic_fp32_add, "__opencl_c_ext_fp32_global_atomic_add=1"},
   {&Features::atomic_fp32_add, "__opencl_c_ext_fp32_local_atomic_add=1"},
   {&Features::atomic_fp32_minmax, "cl_ext_float_atomics=1"},
   {&Features::atomic_fp32_minmax, "__opencl_c_ext_fp32_global_atomic_min_max=1"},
   {&Features::atomic_fp32_minmax, "__opencl_c_ext_fp32_local_atomic_min_max=1"},
   {&Features::extended_bit_ops, "cl_khr_extended_bit_ops=1"},
   {&Features::fp16, "+cl_khr_fp16"},
   {&Features::fp64, "+cl_khr_fp64"},
   {&Features::fp64, "+__opencl_c_fp64"},
   {&Features::program_scope_global_variables, "+__opencl_c_program_scope_global_variables"},
   {&Features::generic_address_space, "+__opencl_c_generic_address_space"},
   {&Features::device_enqueue, "+__opencl_c_device_enqueue"},
   {&Features::work_group_collective_functions, "+__opencl_c_work_group_collective_functions"},
   /* the declarations inside clang look for the macro only */
   {&Features::work_group_collective_functions, "__opencl_c_work_group_collective_functions=1"},
   {&Features::pipes, "+__opencl_c_pipes"},
   {&Features::int64, "+cles_khr_int64"},
   {&Features::int64, "+__opencl_c_int64"},
   {&Features::images, "+__opencl_c_images"},
   {&Features::images_read_write, "+__opencl_c_read_write_images"},
   {&Features::images_write_3d, "+cl_khr_3d_image_writes"},
   {&Features::images_write_3d, "+__opencl_c_3d_image_writes"},
   {&Features::images_depth, "+cl_khr_depth_images"},
   {&Features::images_gl_depth, "cl_khr_gl_depth_images=1"},
   /* rusticl reports both for every device with images, without setting their features */
   {&Features::images, "+cl_khr_mipmap_image"},
   {&Features::images, "+cl_khr_mipmap_image_writes"},
   {&Features::images_mipmap, "+cl_khr_mipmap_image"},
   {&Features::images_mipmap_writes, "+cl_khr_mipmap_image_writes"},
   {&Features::images_gl_msaa, "+cl_khr_gl_msaa_sharing"},
   {&Features::images_unorm_int_2_101010, "__opencl_c_ext_image_unorm_int_2_101010=1"},
#if LLVM_VERSION_MAJOR < 20 || (LLVM_VERSION_MAJOR == 20 && LLVM_VERSION_MINOR < 1)
   {&Features::images_unorm_int_2_101010, "CLK_UNORM_INT_2_101010_EXT=0x10E5"},
#endif
   {&Features::intel_subgroups, "+cl_intel_subgroups"},
   {&Features::kernel_clock, "cl_khr_kernel_clock=1"},
   {&Features::kernel_clock, "__opencl_c_kernel_clock_scope_device=1"},
   {&Features::kernel_clock, "__opencl_c_kernel_clock_scope_sub_group=1"},
   {&Features::subgroups, "+__opencl_c_subgroups"},
   {&Features::subgroups_ifp, "+cl_khr_subgroups"},
   {&Features::integer_dot_product, "cl_khr_integer_dot_product=1"},
   {&Features::integer_dot_product, "__opencl_c_integer_dot_product_input_4x8bit_packed=1"},
   {&Features::integer_dot_product, "__opencl_c_integer_dot_product_input_4x8bit=1"},
};

/* The same for features that count only together with another one. */
constexpr struct {
   bool Features::*with, Features::*feature;
   const char *adds;
} pairs[] = {
   {&Features::int64, &Features::int64_atomics, "+cl_khr_int64_base_atomics"},
   {&Features::int64, &Features::int64_atomics, "+cl_khr_int64_extended_atomics"},
   {&Features::kernel_clock, &Features::kernel_clock_work_group, "__opencl_c_kernel_clock_scope_work_group=1"},
   {&Features::subgroups, &Features::subgroups_ballot, "cl_khr_subgroup_ballot=1"},
   {&Features::subgroups, &Features::subgroups_clustered, "cl_khr_subgroup_clustered_reduce=1"},
   {&Features::subgroups, &Features::subgroups_extended_types, "cl_khr_subgroup_extended_types=1"},
   {&Features::subgroups, &Features::subgroups_named_barrier, "cl_khr_subgroup_named_barrier=1"},
   {&Features::subgroups, &Features::subgroups_non_uniform_arithmetic, "cl_khr_subgroup_non_uniform_arithmetic=1"},
   {&Features::subgroups, &Features::subgroups_non_uniform_vote, "cl_khr_subgroup_non_uniform_vote=1"},
   {&Features::subgroups, &Features::subgroups_rotate, "cl_khr_subgroup_rotate=1"},
   {&Features::subgroups, &Features::subgroups_shuffle, "cl_khr_subgroup_shuffle=1"},
   {&Features::subgroups, &Features::subgroups_shuffle_relative, "cl_khr_subgroup_shuffle_relative=1"},
};

void
add_features(clang::CompilerInstance &c, const clc_compile_args &args)
{
   auto &ext = c.getTargetOpts().OpenCLExtensionsAsWritten;
   auto &pp = c.getPreprocessorOpts();
   auto add = [&](const char *what) {
      if (*what == '+')
         ext.push_back(what);
      else
         pp.addMacroDef(what);
   };

   /* clang takes these two as a sign to enable extensions on its own */
   pp.addMacroUndef("__SPIR__");
   pp.addMacroUndef("__SPIRV__");
   ext.push_back("-all");
   for (const char *always :
        {"+cl_khr_byte_addressable_store", "+cl_khr_global_int32_base_atomics", "+cl_khr_global_int32_extended_atomics",
         "+cl_khr_local_int32_base_atomics", "+cl_khr_local_int32_extended_atomics", "cl_khr_expect_assume=1"})
      add(always);
   if (args.c_compatible)
      add("+__cl_clang_bitfields");
   for (auto &a : additions)
      if (args.features.*a.feature)
         add(a.adds);
   for (auto &p : pairs)
      if (args.features.*p.with && args.features.*p.feature)
         add(p.adds);
   /* clang defines them always */
   if (!args.features.int64)
      pp.addMacroUndef("__opencl_c_int64");
   if (!args.features.images)
      pp.addMacroUndef("__IMAGE_SUPPORT__");
}

/* cl_khr_work_group_uniform_arithmetic, which clang does not declare. libclc has the functions for
 * mul, the others are instructions of SPIR-V. The macro of the collective functions is also there in
 * OpenCL C 1, which has neither them nor, before 1.2, static.
 */
const char work_group_ops[] = R"(#if __OPENCL_C_VERSION__ == 200 || (__OPENCL_C_VERSION__ >= 300 && defined(__opencl_c_work_group_collective_functions))
#define cl_khr_work_group_uniform_arithmetic 1
#define __ovld __attribute__((overloadable))
#define __mul1(t) t __ovld work_group_reduce_mul(t); t __ovld work_group_scan_inclusive_mul(t); t __ovld work_group_scan_exclusive_mul(t);
__mul1(int) __mul1(uint) __mul1(long) __mul1(ulong) __mul1(float)
#ifdef cl_khr_fp64
__mul1(double)
#endif
#ifdef cl_khr_fp16
#pragma OPENCL EXTENSION cl_khr_fp16 : enable
__mul1(half)
#endif
#define __op1(t, n, spv) \
static inline t __ovld work_group_reduce_##n(t x) { return spv(2, 0, x); } \
static inline t __ovld work_group_scan_inclusive_##n(t x) { return spv(2, 1, x); } \
static inline t __ovld work_group_scan_exclusive_##n(t x) { return spv(2, 2, x); }
#define __bit1(t, n, spv) t __ovld spv(int, int, t); __op1(t, n, spv)
#define __bit4(n, spv) __bit1(int, n, spv) __bit1(uint, n, spv) __bit1(long, n, spv) __bit1(ulong, n, spv)
__bit4(and, __spirv_GroupBitwiseAndKHR)
__bit4(or, __spirv_GroupBitwiseOrKHR)
__bit4(xor, __spirv_GroupBitwiseXorKHR)
#define __log1(n, spv) \
bool __ovld spv(int, int, bool); \
static inline int __ovld work_group_reduce_##n(int x) { return spv(2, 0, x != 0) ? 1 : 0; } \
static inline int __ovld work_group_scan_inclusive_##n(int x) { return spv(2, 1, x != 0) ? 1 : 0; } \
static inline int __ovld work_group_scan_exclusive_##n(int x) { return spv(2, 2, x != 0) ? 1 : 0; }
__log1(logical_and, __spirv_GroupLogicalAndKHR)
__log1(logical_or, __spirv_GroupLogicalOrKHR)
__log1(logical_xor, __spirv_GroupLogicalXorKHR)
#undef __mul1
#undef __op1
#undef __bit1
#undef __bit4
#undef __log1
#undef __ovld
#endif
)";

/* The declarations are a third of clang's work on a small program. A program without them still
 * gets the macro and the pragma.
 */
const char no_work_group_ops[] = R"(#if __OPENCL_C_VERSION__ == 200 || (__OPENCL_C_VERSION__ >= 300 && defined(__opencl_c_work_group_collective_functions))
#define cl_khr_work_group_uniform_arithmetic 1
#ifdef cl_khr_fp16
#pragma OPENCL EXTENSION cl_khr_fp16 : enable
#endif
#endif
)";

/* In doubt yes: the name can come from a file (which takes an "include"), be put together from pieces or be split by a
 * backslash or a trigraph.
 */
bool
may_use_work_group_ops(const clc_compile_args &args)
{
   auto sign = [](StringRef s) {
      for (const char *t : {"work_group_", "include", "##", "%:", "\\", "?\?"})
         if (s.contains(t))
            return true;
      return false;
   };
   return sign(args.source.value) || std::any_of(args.args, args.args + args.num_args, sign);
}

/* Where clang finds opencl-c.h and opencl-c-base.h: inside of this library, or next to clang. */
bool
add_headers(clang::CompilerInstance &c, const clc_logger *log)
{
   auto &search = c.getHeaderSearchOpts();
   auto path = [&](StringRef p) { search.AddPath(p, clang::frontend::Angled, false, false); };
#ifdef USE_STATIC_OPENCL_C_H
   (void)log;
   search.UseBuiltinIncludes = search.UseStandardSystemIncludes = false;
   path("/__clc/c");
   auto file = [&](const char *name, StringRef text) {
      c.getPreprocessorOpts().addRemappedFile(name, MemoryBuffer::getMemBuffer(text).release());
   };
   file("/__clc/c/opencl-c-base.h", StringRef(opencl_c_base_source, std::size(opencl_c_base_source) - 1));
   file("/__clc/c/opencl-c.h", StringRef(opencl_c_source, std::size(opencl_c_source) - 1));
#else
   char *clang_lib = util_dl_get_path_from_proc((const void *)clang::CompilerInvocation::CreateFromArgs);
   if (!clang_lib) {
      clc_error(log, "Couldn't find libclang path.\n");
      return false;
   }
#if LLVM_VERSION_MAJOR >= 22
   const std::string dir = clang::GetResourcesPath(clang_lib) + "/include";
#elif LLVM_VERSION_MAJOR >= 20
   const std::string dir = clang::driver::Driver::GetResourcesPath(clang_lib) + "/include";
#else
   const std::string dir = clang::driver::Driver::GetResourcesPath(clang_lib, CLANG_RESOURCE_DIR) + "/include";
#endif
   free(clang_lib);
   search.UseBuiltinIncludes = search.UseStandardSystemIncludes = true;
   search.ResourceDir = dir;
   path(dir);
   path(LLVM_LIB_DIR "/clang/" + std::to_string(LLVM_VERSION_MAJOR) + "/include");
#endif
   return true;
}

std::unique_ptr<llvm::Module>
compile(llvm::LLVMContext &llvm, const clc_compile_args &args, const clc_logger *log, struct set *dependencies)
{
   std::string text;
   llvm::raw_string_ostream out(text);
   clang::CompilerInstance c;
   std::shared_ptr<clang::DependencyCollector> files;
   if (dependencies) {
      files = std::make_shared<clang::DependencyCollector>();
      c.addDependencyCollector(files);
   }

   std::vector<const char *> options = {
      args.source.name,
      "-triple", args.address_bits == 32 ? "spir-unknown-unknown" : "spirv64-unknown-unknown",
      /* no modules for the headers: they cannot come from memory */
      "-fdeclare-opencl-builtins",
      /* the application's options come later and win */
      "-cl-std=cl1.2",
      /* the translator knows no memset of variable size and not all that LLVM's optimizer makes */
      "-fno-builtin-memset", "-O0",
      /* inline functions have to be there */
      "-fgnu89-inline",
   };
   options.insert(options.end(), args.args, args.args + args.num_args);

#if LLVM_VERSION_MAJOR >= 21
   clang::DiagnosticOptions &how = c.getDiagnosticOpts();
   clang::DiagnosticsEngine first(new clang::DiagnosticIDs, how, new clang::TextDiagnosticPrinter(out, how));
#else
   clang::DiagnosticOptions *how = &c.getDiagnosticOpts();
   clang::DiagnosticsEngine first(new clang::DiagnosticIDs, how, new clang::TextDiagnosticPrinter(out, how));
#endif
   if (!clang::CompilerInvocation::CreateFromArgs(c.getInvocation(), options, first) || first.hasErrorOccurred()) {
      clc_error(log, "%sErrors in the options for clang.\n", text.c_str());
      return {};
   }
   /* Otherwise clang writes the number of errors to stderr. */
   c.getDiagnosticOpts().ShowCarets = false;
#if LLVM_VERSION_MAJOR == 20 || LLVM_VERSION_MAJOR == 21
   c.createDiagnostics(*llvm::vfs::getRealFileSystem(), new clang::TextDiagnosticPrinter(out, how));
#else
   c.createDiagnostics(new clang::TextDiagnosticPrinter(out, how));
#endif
#if LLVM_VERSION_MAJOR >= 21
   c.setTarget(clang::TargetInfo::CreateTargetInfo(c.getDiagnostics(), c.getInvocation().getTargetOpts()));
#else
   c.setTarget(clang::TargetInfo::CreateTargetInfo(c.getDiagnostics(), c.getInvocation().TargetOpts));
#endif
   c.getFrontendOpts().ProgramAction = clang::frontend::EmitLLVMOnly;

   auto &pp = c.getPreprocessorOpts();
   if (!add_headers(c, log))
      return {};
   add_features(c, args);
   pp.Includes.push_back("opencl-c-base.h");
   if (args.features.intel_subgroups)
      pp.Includes.push_back("opencl-c.h");
   if (args.features.work_group_uniform_arithmetic) {
      static const char name[] = "/__clc/cl_khr_work_group_uniform_arithmetic.h";
      const char *decls = may_use_work_group_ops(args) ? work_group_ops : no_work_group_ops;
      pp.addRemappedFile(name, MemoryBuffer::getMemBuffer(decls).release());
      pp.Includes.push_back(name);
   }
   if (args.num_headers) {
      static const char dir[] = "/__clc/h";
      c.getHeaderSearchOpts().AddPath(dir, clang::frontend::Quoted, false, false);
      for (unsigned i = 0; i < args.num_headers; i++) {
         llvm::SmallString<128> name(dir);
         llvm::sys::path::append(name, llvm::sys::path::convert_to_slash(args.headers[i].name));
         pp.addRemappedFile(name, MemoryBuffer::getMemBufferCopy(args.headers[i].value).release());
      }
   }
   pp.addRemappedFile(args.source.name, MemoryBuffer::getMemBufferCopy(args.source.value).release());

   clang::EmitLLVMOnlyAction action(&llvm);
   if (!c.ExecuteAction(action)) {
      clc_error(log, "%sError executing LLVM compilation action.\n", text.c_str());
      return {};
   }
   if (files)
      for (const std::string &f : files->getDependencies())
         _mesa_set_add(dependencies, ralloc_strdup(dependencies, f.c_str()));
   auto module = action.takeModule();
   if (module && clc_debug("dump_llvm")) {
      std::string ir;
      llvm::raw_string_ostream(ir) << *module;
      fwrite(ir.data(), 1, ir.size(), stdout);
   }
   return module;
}

/* convert_int4_rtz(uint4) and the like: rounding does nothing between integers, and the translator
 * knows only the names without it. Returns the name without it, or nothing.
 */
std::string
without_rounding(StringRef name)
{
   size_t length;
   StringRef s = name;
   if (!s.consume_front("_Z") || s.consumeInteger(10, length) || length > s.size())
      return {};
   StringRef function = s.take_front(length), argument = s.drop_front(length), type = function;
   if (!type.consume_front("convert_"))
      return {};
   type.consume_front("u");
   if (!type.consume_front("char") && !type.consume_front("short") && !type.consume_front("int") &&
       !type.consume_front("long"))
      return {};
   for (const char *n : {"16", "2", "3", "4", "8"})
      if (type.consume_front(n))
         break;
   type.consume_front("_sat");
   if (type.size() != 4 || !type.consume_front("_rt") || !StringRef("enpz").contains(type[0]))
      return {};
   StringRef element = argument;
   unsigned n;
   if (element.consume_front("Dv") && (element.consumeInteger(10, n) || !element.consume_front("_")))
      return {};
   if (element.size() != 1 || !StringRef("cahstijlm").contains(element[0]))
      return {};
   function = function.drop_back(4);
   return ("_Z" + llvm::Twine(function.size()) + function + argument).str();
}

void
drop_rounding(llvm::Module &m)
{
   for (llvm::Function &f : llvm::make_early_inc_range(m)) {
      const std::string plain = f.isDeclaration() ? without_rounding(f.getName()) : std::string();
      if (plain.empty())
         continue;
      llvm::Function *known = m.getFunction(plain);
      if (!known) {
         f.setName(plain);
      } else if (known->getFunctionType() == f.getFunctionType()) {
         f.replaceAllUsesWith(known);
         f.eraseFromParent();
      }
   }
}

/* The translator ends the whole process at what it cannot write (SPIRVErrorLog::checkError calls exit()). So
 * look for what a program in OpenCL C can bring about, and say it in the log of the build.
 */
const char *
untranslatable(llvm::Type *t, llvm::SmallPtrSetImpl<llvm::Type *> &seen)
{
   if (!seen.insert(t).second)
      return nullptr;
   if (t->isIntegerTy() && !t->isIntegerTy(1) && !t->isIntegerTy(8) && !t->isIntegerTy(16) && !t->isIntegerTy(32) &&
       !t->isIntegerTy(64))
      return "integers of other sizes than 8, 16, 32 and 64 bits";
   if (t->isArrayTy() && !t->getArrayNumElements())
      return "arrays without elements";
   if (t->isVectorTy() && t->getScalarType()->isPointerTy())
      return "vectors of pointers";
   for (llvm::Type *part : t->subtypes())
      if (const char *what = untranslatable(part, seen))
         return what;
   return nullptr;
}

const char *
untranslatable(llvm::Module &m)
{
   llvm::SmallPtrSet<llvm::Type *, 32> seen;
   const char *what = nullptr;
   for (llvm::GlobalVariable &g : m.globals())
      if ((what = untranslatable(g.getValueType(), seen)))
         return what;
   for (llvm::Function &f : m) {
      if (!f.isIntrinsic() && (what = untranslatable(f.getFunctionType(), seen)))
         return what;
      for (llvm::Instruction &i : llvm::instructions(f)) {
         if (auto *call = llvm::dyn_cast<llvm::CallBase>(&i)) {
            if (call->isInlineAsm())
               return "inline assembly";
            if (call->isIndirectCall())
               return "pointers to functions";
            continue;
         }
         llvm::Type *used = nullptr;
         if (auto *a = llvm::dyn_cast<llvm::AllocaInst>(&i))
            used = a->getAllocatedType();
         else if (auto *g = llvm::dyn_cast<llvm::GetElementPtrInst>(&i))
            used = g->getSourceElementType();
         if ((what = untranslatable(i.getType(), seen)) || (used && (what = untranslatable(used, seen))))
            return what;
      }
   }
   return nullptr;
}

bool
translate(llvm::Module &m, const clc_compile_args &args, const clc_logger *log, clc_binary *out)
{
   using SPIRV::VersionNumber;
   static constexpr VersionNumber versions[] = {VersionNumber::MaximumVersion, VersionNumber::SPIRV_1_0,
                                                VersionNumber::SPIRV_1_1,      VersionNumber::SPIRV_1_2,
                                                VersionNumber::SPIRV_1_3,      VersionNumber::SPIRV_1_4};
   if (unsigned(args.spirv_version) >= std::size(versions)) {
      clc_error(log, "Invalid/unsupported SPIRV specified.\n");
      return false;
   }

   /* What Mesa's reader of SPIR-V can do in any case. */
   static const char *const usual[] = {"SPV_EXT_shader_atomic_float_add", "SPV_EXT_shader_atomic_float_min_max",
                                       "SPV_KHR_float_controls", nullptr};
   SPIRV::TranslatorOpts::ExtensionsStatusMap allowed;
   for (auto e = args.allowed_spirv_extensions ? args.allowed_spirv_extensions : usual; *e; e++) {
#define EXT(X) \
   if (!strcmp(*e, #X)) \
      allowed[SPIRV::ExtensionID::X] = true;
#include <LLVMSPIRVLib/LLVMSPIRVExtensions.inc>
#undef EXT
   }

   if (const char *what = untranslatable(m)) {
      clc_error(log, "The program uses %s, which SPIR-V for OpenCL does not have.\n", what);
      return false;
   }

   SPIRV::TranslatorOpts o(versions[args.spirv_version], allowed);
   /* the types of the arguments as the program writes them, for clc_parse_spirv() */
   o.setPreserveOCLKernelArgTypeMetadataThroughString(true);
   std::ostringstream spirv;
   std::string text;
   if (!llvm::writeSpirv(&m, o, spirv, text)) {
      clc_error(log, "%sTranslation from LLVM IR to SPIR-V failed.\n", text.c_str());
      return false;
   }
   const std::string s = spirv.str();
   void *mem = malloc(s.size());
   if (!mem)
      return false;
   *out = {memcpy(mem, s.data(), s.size()), s.size()};
   return true;
}

void
#if LLVM_VERSION_MAJOR >= 19
message(const llvm::DiagnosticInfo *info, void *log)
{
   std::string text;
   llvm::raw_string_ostream out(text);
   llvm::DiagnosticPrinterRawOStream printer(out);
   info->print(printer);
   clc_error(static_cast<const clc_logger *>(log), "%s", text.c_str());
}
#else
#error "clc needs LLVM 19 or later"
#endif

} // namespace

bool
clc_compile_c_to_spirv(const clc_compile_args *args, const clc_logger *log, clc_binary *out, struct set *dependencies)
{
   if (args->use_llvm_spirv_target) {
      clc_error(log, "The SPIR-V target of LLVM is not used: up to LLVM 22 it writes other orders and scopes for atomics "
                     "than the program says.\n");
      return false;
   }
   llvm::LLVMContext llvm;
   llvm.setDiagnosticHandlerCallBack(message, const_cast<clc_logger *>(log));
   auto module = compile(llvm, *args, log, dependencies);
   if (!module)
      return false;
   drop_rounding(*module);
   return translate(*module, *args, log, out);
}

bool
clc_hash_compiler(blake3_hasher *ctx)
{
   /* One function of each library that decides what comes out. */
   bool (*const write)(llvm::Module *, const SPIRV::TranslatorOpts &, std::ostream &, std::string &) = llvm::writeSpirv;
   return disk_cache_get_function_identifier((void *)clc_compile_c_to_spirv, ctx) &&
          disk_cache_get_function_identifier((void *)LLVMContextCreate, ctx) &&
          disk_cache_get_function_identifier((void *)clang::getClangFullVersion, ctx) &&
          disk_cache_get_function_identifier((void *)write, ctx);
}
