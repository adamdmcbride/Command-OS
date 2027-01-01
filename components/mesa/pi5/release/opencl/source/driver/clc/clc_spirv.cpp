/*
 * Copyright © Microsoft Corporation
 * SPDX-License-Identifier: MIT
 *
 * What the OpenCL front ends must know about a SPIR-V module: its kernels, their arguments and its
 * specialization constants. And setting those constants. Needs no library: neither LLVM nor
 * SPIRV-Tools. Everything that is read is checked against the end of its instruction; whether the
 * module is valid SPIR-V is up to clc_validate_spirv().
 */
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "clc_helpers.h"
#include "compiler/spirv/spirv.h"

namespace {

struct Instruction {
   SpvOp op;
   const uint32_t *w; /* w[0] is length and opcode */
   size_t len;

   /* The text that starts at word i; data() is null if it does not end inside. */
   std::string_view text(size_t i) const
   {
      if (i >= len)
         return {};
      const char *s = reinterpret_cast<const char *>(w + i);
      const size_t room = (len - i) * 4, n = strnlen(s, room);
      return n < room ? std::string_view(s, n) : std::string_view();
   }
};

struct Module {
   const uint32_t *w = nullptr;
   size_t n = 0;

   Module(const clc_binary &b, const clc_logger *log)
   {
      const auto *p = static_cast<const uint32_t *>(b.data);
      if (b.size % 4 || b.size < 5 * 4 || p[0] != SpvMagicNumber) {
         clc_error(log, "This is not SPIR-V in the byte order of this machine.\n");
         return;
      }
      w = p;
      n = b.size / 4;
   }

   /* Calls f for each instruction until it says stop. False if the module is broken. */
   enum Next { go, stop, broken };
   template<class F>
   bool each(const clc_logger *log, F f) const
   {
      for (size_t i = 5; i < n;) {
         const size_t len = w[i] >> SpvWordCountShift;
         const Next next = !len || len > n - i ? broken
                                              : f(Instruction{SpvOp(w[i] & SpvOpCodeMask), w + i, len});
         if (next == broken)
            clc_error(log, "The SPIR-V instruction at word %zu is broken.\n", i);
         if (next != go)
            return next == stop;
         i += len;
      }
      return n != 0;
   }
};

struct Arg {
   clc_kernel_arg_address_qualifier space = CLC_KERNEL_ARG_ADDRESS_PRIVATE;
   unsigned access = 0, qualifiers = 0;
   std::string_view name, type_name;
};

struct Kernel {
   std::string_view name;
   size_t first = 0, count = 0; /* arguments */
   uint32_t vec_hint = 0, size[3] = {}, size_hint[3] = {};
};

/* Pairs of an id and something that belongs to it, to be looked up once all are there. */
template<class T>
struct Lookup {
   std::vector<std::pair<uint32_t, T>> list;
   void add(uint32_t id, T t) { list.emplace_back(id, t); }
   void sort()
   {
      std::stable_sort(list.begin(), list.end(), [](auto &a, auto &b) { return a.first < b.first; });
   }
   template<class F>
   void find(uint32_t id, F f) const
   {
      auto i = std::lower_bound(list.begin(), list.end(), id,
                                [](auto &a, uint32_t b) { return a.first < b; });
      for (; i != list.end() && i->first == id; ++i)
         f(i->second);
   }
};

struct Decoration {
   uint32_t kind, value;
};

struct Reader {
   std::vector<Kernel> kernels;
   std::vector<Arg> args;
   std::unordered_map<uint32_t, size_t> function; /* index of the kernel */
   Lookup<size_t> by_id, by_type;                 /* indices of arguments */
   Lookup<Decoration> decorations;
   std::vector<Instruction> groups;
   Lookup<clc_spec_constant_type> types;
   Lookup<uint32_t> constants; /* the type of each specialization constant */
   std::vector<std::pair<std::string_view, bool>> arg_texts; /* true: qualifiers, false: types */
   std::vector<clc_parsed_spec_constant> spec;

   template<class F>
   void args_of_type(uint32_t type, F f)
   {
      by_type.find(type, [&](size_t i) { f(args[i]); });
   }

   Module::Next functions(const Instruction &in, Kernel **now);
   Module::Next globals(const Instruction &in);
   void decorate(uint32_t id, const Decoration &d);
   void finish();
   void text(std::string_view s, bool qualifiers,
             const std::vector<std::pair<std::string_view, size_t>> &names);
   bool read(const Module &m, const clc_logger *log);
   bool write(clc_parsed_spirv *out) const;
};

/* The first walk goes through all functions, for the ids and types of the arguments. */
Module::Next
Reader::functions(const Instruction &in, Kernel **now)
{
   switch (in.op) {
   case SpvOpEntryPoint: {
      const std::string_view name = in.text(3);
      if (!name.data())
         return Module::broken;
      /* One function can have several entry points. The first one counts. */
      if (function.emplace(in.w[2], kernels.size()).second)
         kernels.push_back({name});
      break;
   }
   case SpvOpFunction: {
      if (in.len < 5)
         return Module::broken;
      auto f = function.find(in.w[2]);
      *now = f == function.end() || kernels[f->second].count ? nullptr : &kernels[f->second];
      if (*now)
         (*now)->first = args.size();
      break;
   }
   case SpvOpFunctionParameter:
      if (in.len < 3)
         return Module::broken;
      if (*now) {
         by_id.add(in.w[2], args.size());
         by_type.add(in.w[1], args.size());
         args.push_back({});
         (*now)->count++;
      }
      break;
   default:
      break;
   }
   return Module::go;
}

static clc_spec_constant_type
number_type(bool is_float, uint32_t bits, bool is_signed)
{
   switch (bits) {
   case 8:
      return is_float    ? CLC_SPEC_CONSTANT_UNKNOWN
             : is_signed ? CLC_SPEC_CONSTANT_INT8
                         : CLC_SPEC_CONSTANT_UINT8;
   case 16:
      return is_float    ? CLC_SPEC_CONSTANT_HALF
             : is_signed ? CLC_SPEC_CONSTANT_INT16
                         : CLC_SPEC_CONSTANT_UINT16;
   case 32:
      return is_float    ? CLC_SPEC_CONSTANT_FLOAT
             : is_signed ? CLC_SPEC_CONSTANT_INT32
                         : CLC_SPEC_CONSTANT_UINT32;
   case 64:
      return is_float    ? CLC_SPEC_CONSTANT_DOUBLE
             : is_signed ? CLC_SPEC_CONSTANT_INT64
                         : CLC_SPEC_CONSTANT_UINT64;
   default:
      return CLC_SPEC_CONSTANT_UNKNOWN;
   }
}

static clc_kernel_arg_address_qualifier
address_space(uint32_t storage)
{
   switch (storage) {
   case SpvStorageClassCrossWorkgroup:
      return CLC_KERNEL_ARG_ADDRESS_GLOBAL;
   case SpvStorageClassWorkgroup:
      return CLC_KERNEL_ARG_ADDRESS_LOCAL;
   case SpvStorageClassUniformConstant:
      return CLC_KERNEL_ARG_ADDRESS_CONSTANT;
   default:
      return CLC_KERNEL_ARG_ADDRESS_PRIVATE;
   }
}

/* The second walk goes through everything that comes before the functions. */
Module::Next
Reader::globals(const Instruction &in)
{
   const uint32_t *w = in.w;
   auto need = [&](size_t len) { return in.len < len; };
   switch (in.op) {
   case SpvOpExecutionMode: {
      if (need(3))
         return Module::broken;
      const uint32_t mode = w[2];
      if (mode == SpvExecutionModeVecTypeHint ? need(4)
          : mode == SpvExecutionModeLocalSize || mode == SpvExecutionModeLocalSizeHint ? need(6) : false)
         return Module::broken;
      auto f = function.find(w[1]);
      if (f == function.end())
         break;
      Kernel &k = kernels[f->second];
      if (mode == SpvExecutionModeVecTypeHint)
         k.vec_hint = w[3];
      else if (mode == SpvExecutionModeLocalSize)
         std::copy(w + 3, w + 6, k.size);
      else if (mode == SpvExecutionModeLocalSizeHint)
         std::copy(w + 3, w + 6, k.size_hint);
      break;
   }
   case SpvOpString: {
      std::string_view s = in.text(2);
      if (!s.data())
         return Module::broken;
      for (bool qualifiers : {false, true}) {
         const std::string_view start = qualifiers ? "kernel_arg_type_qual." : "kernel_arg_type.";
         if (s.substr(0, start.size()) == start)
            arg_texts.emplace_back(s.substr(start.size()), qualifiers);
      }
      break;
   }
   case SpvOpName: {
      const std::string_view name = in.text(2);
      if (!name.data())
         return Module::broken;
      by_id.find(w[1], [&](size_t i) {
         if (args[i].name.empty())
            args[i].name = name;
      });
      break;
   }
   case SpvOpDecorate: {
      if (need(3))
         return Module::broken;
      const uint32_t kind = w[2];
      const bool has_value = kind == SpvDecorationSpecId || kind == SpvDecorationFuncParamAttr;
      if (has_value && need(4))
         return Module::broken;
      if (has_value || kind == SpvDecorationVolatile || kind == SpvDecorationConstant ||
          kind == SpvDecorationRestrict)
         decorations.add(w[1], {kind, has_value ? w[3] : 0});
      break;
   }
   case SpvOpGroupDecorate:
      if (need(2))
         return Module::broken;
      groups.push_back(in);
      break;
   case SpvOpTypeBool:
      if (need(2))
         return Module::broken;
      types.add(w[1], CLC_SPEC_CONSTANT_BOOL);
      break;
   case SpvOpTypeInt:
      if (need(4))
         return Module::broken;
      types.add(w[1], number_type(false, w[2], w[3]));
      break;
   case SpvOpTypeFloat:
      if (need(3))
         return Module::broken;
      /* A fourth word names another encoding than IEEE's, which has no name in OpenCL. */
      types.add(w[1], in.len > 3 ? CLC_SPEC_CONSTANT_UNKNOWN : number_type(true, w[2], false));
      break;
   case SpvOpTypePointer:
   case SpvOpTypeUntypedPointerKHR:
      if (need(3))
         return Module::broken;
      args_of_type(w[1], [&](Arg &a) {
         a.space = address_space(w[2]);
         if (a.space == CLC_KERNEL_ARG_ADDRESS_CONSTANT)
            a.qualifiers |= CLC_KERNEL_ARG_TYPE_CONST;
      });
      break;
   case SpvOpTypeImage: {
      if (need(9))
         return Module::broken;
      const uint32_t q = in.len > 9 ? w[9] : uint32_t(SpvAccessQualifierReadOnly);
      args_of_type(w[1], [&](Arg &a) {
         a.space = CLC_KERNEL_ARG_ADDRESS_GLOBAL;
         a.access = q == SpvAccessQualifierWriteOnly   ? CLC_KERNEL_ARG_ACCESS_WRITE
                    : q == SpvAccessQualifierReadWrite ? CLC_KERNEL_ARG_ACCESS_READ | CLC_KERNEL_ARG_ACCESS_WRITE
                                                       : CLC_KERNEL_ARG_ACCESS_READ;
      });
      break;
   }
   case SpvOpTypePipe:
      if (need(2))
         return Module::broken;
      args_of_type(w[1], [&](Arg &a) {
         a.space = CLC_KERNEL_ARG_ADDRESS_GLOBAL;
         a.qualifiers |= CLC_KERNEL_ARG_TYPE_PIPE;
      });
      break;
   case SpvOpSpecConstant:
   case SpvOpSpecConstantTrue:
   case SpvOpSpecConstantFalse:
      if (need(3))
         return Module::broken;
      constants.add(w[2], w[1]);
      break;
   case SpvOpFunction:
      return Module::stop;
   default:
      break;
   }
   return Module::go;
}

void
Reader::decorate(uint32_t id, const Decoration &d)
{
   if (d.kind == SpvDecorationSpecId) {
      clc_parsed_spec_constant c = {d.value, CLC_SPEC_CONSTANT_UNKNOWN};
      constants.find(id, [&](uint32_t type) {
         types.find(type, [&](clc_spec_constant_type t) { c.type = t; });
         spec.push_back(c);
      });
      return;
   }
   const unsigned q = d.kind == SpvDecorationVolatile   ? CLC_KERNEL_ARG_TYPE_VOLATILE
                      : d.kind == SpvDecorationConstant ? CLC_KERNEL_ARG_TYPE_CONST
                      : d.kind == SpvDecorationRestrict ? CLC_KERNEL_ARG_TYPE_RESTRICT
                      : d.value == SpvFunctionParameterAttributeNoAlias ? CLC_KERNEL_ARG_TYPE_RESTRICT
                      : d.value == SpvFunctionParameterAttributeNoWrite ? CLC_KERNEL_ARG_TYPE_CONST
                                                                        : 0;
   by_id.find(id, [&](size_t i) { args[i].qualifiers |= q; });
}

/* The translator leaves the names of the types as "kernel.type of the first,type of the second,". */
void
Reader::text(std::string_view s, bool qualifiers,
             const std::vector<std::pair<std::string_view, size_t>> &names)
{
   for (size_t dot = s.find('.'); dot != s.npos; dot = s.find('.', dot + 1)) {
      auto k = std::lower_bound(names.begin(), names.end(), std::make_pair(s.substr(0, dot), size_t(0)));
      for (; k != names.end() && k->first == s.substr(0, dot); ++k) {
         std::string_view rest = s.substr(dot + 1);
         for (size_t i = 0, end; i < kernels[k->second].count && (end = rest.find(',')) != rest.npos; i++) {
            Arg &a = args[kernels[k->second].first + i];
            const std::string_view one = rest.substr(0, end);
            rest.remove_prefix(end + 1);
            if (!qualifiers)
               a.type_name = one;
            else
               a.qualifiers |= (one.find("const") != one.npos ? CLC_KERNEL_ARG_TYPE_CONST : 0) |
                               (one.find("pipe") != one.npos ? CLC_KERNEL_ARG_TYPE_PIPE : 0);
         }
      }
   }
}

void
Reader::finish()
{
   types.sort();
   constants.sort();
   decorations.sort();
   for (auto &d : decorations.list)
      decorate(d.first, d.second);
   for (const Instruction &g : groups)
      decorations.find(g.w[1], [&](const Decoration &d) {
         for (size_t i = 2; i < g.len; i++)
            decorate(g.w[i], d);
      });
   /* Two constants can share a number. They get the same value, so one entry is enough. */
   std::stable_sort(spec.begin(), spec.end(), [](auto &a, auto &b) { return a.id < b.id; });
   spec.erase(std::unique(spec.begin(), spec.end(), [](auto &a, auto &b) { return a.id == b.id; }),
              spec.end());

   if (arg_texts.empty())
      return;
   std::vector<std::pair<std::string_view, size_t>> names;
   for (size_t i = 0; i < kernels.size(); i++)
      names.emplace_back(kernels[i].name, i);
   std::sort(names.begin(), names.end());
   for (auto &t : arg_texts)
      text(t.first, t.second, names);
}

bool
Reader::read(const Module &m, const clc_logger *log)
{
   Kernel *now = nullptr;
   if (!m.each(log, [&](const Instruction &in) { return functions(in, &now); }))
      return false;
   by_id.sort();
   by_type.sort();
   if (!m.each(log, [&](const Instruction &in) { return globals(in); }))
      return false;
   finish();
   return true;
}

/* All in one piece of memory, which starts with the kernels. */
bool
Reader::write(clc_parsed_spirv *out) const
{
   size_t chars = 0;
   for (const Kernel &k : kernels)
      chars += k.name.size() + 1;
   for (const Arg &a : args)
      chars += a.name.size() + a.type_name.size() + 2;
   const size_t at_args = std::max<size_t>(kernels.size(), 1) * sizeof(clc_kernel_info);
   const size_t at_spec = at_args + args.size() * sizeof(clc_kernel_arg);
   const size_t at_text = at_spec + spec.size() * sizeof(clc_parsed_spec_constant);
   static_assert(alignof(clc_kernel_info) >= alignof(clc_kernel_arg) &&
                 alignof(clc_kernel_arg) >= alignof(clc_parsed_spec_constant));
   char *mem = static_cast<char *>(calloc(1, at_text + chars));
   if (!mem)
      return false;

   auto *k = reinterpret_cast<clc_kernel_info *>(mem);
   auto *a = reinterpret_cast<clc_kernel_arg *>(mem + at_args);
   auto *s = reinterpret_cast<clc_parsed_spec_constant *>(mem + at_spec);
   char *t = mem + at_text;
   auto keep = [&](std::string_view v) {
      char *start = t;
      memcpy(t, v.data(), v.size());
      t += v.size() + 1;
      return start;
   };
   *out = {k, unsigned(kernels.size()), spec.empty() ? nullptr : s, unsigned(spec.size())};
   for (const Kernel &in : kernels) {
      k->name = keep(in.name);
      k->num_args = in.count;
      k->args = in.count ? a + in.first : nullptr;
      k->vec_hint_size = in.vec_hint >> 16;
      k->vec_hint_type = clc_vec_hint_type(in.vec_hint & 0xffff);
      std::copy(in.size, in.size + 3, k->local_size);
      std::copy(in.size_hint, in.size_hint + 3, k->local_size_hint);
      k++;
   }
   for (const Arg &in : args)
      *a++ = {in.name.empty() ? nullptr : keep(in.name), in.type_name.empty() ? "" : keep(in.type_name),
              in.qualifiers, in.access, in.space};
   std::copy(spec.begin(), spec.end(), s);
   return true;
}

/* A bool is an opcode. Other values are one word, or two for 64 bits; what is narrower than a word
 * is extended like its type. Returns the number of words, 0 if there is no such type.
 */
size_t
literal(clc_spec_constant_type t, const clc_spirv_const_value &v, uint32_t out[2])
{
   out[0] = v.u32;
   switch (t) {
   case CLC_SPEC_CONSTANT_BOOL:
      out[0] = v.b;
      return 1;
   case CLC_SPEC_CONSTANT_INT8:
      out[0] = int32_t(v.i8);
      return 1;
   case CLC_SPEC_CONSTANT_UINT8:
      out[0] = v.u8;
      return 1;
   case CLC_SPEC_CONSTANT_INT16:
      out[0] = int32_t(v.i16);
      return 1;
   case CLC_SPEC_CONSTANT_UINT16:
   case CLC_SPEC_CONSTANT_HALF:
      out[0] = v.u16;
      return 1;
   case CLC_SPEC_CONSTANT_INT32:
   case CLC_SPEC_CONSTANT_UINT32:
   case CLC_SPEC_CONSTANT_FLOAT:
      return 1;
   case CLC_SPEC_CONSTANT_INT64:
   case CLC_SPEC_CONSTANT_UINT64:
   case CLC_SPEC_CONSTANT_DOUBLE:
      memcpy(out, &v.u64, 8);
      return 2;
   case CLC_SPEC_CONSTANT_UNKNOWN:
      break;
   }
   return 0;
}

} // namespace

bool
clc_parse_spirv(const clc_binary *in, const clc_logger *log, clc_parsed_spirv *out)
{
   Reader r;
   return r.read(Module(*in, log), log) && r.write(out);
}

void
clc_free_parsed_spirv(clc_parsed_spirv *p)
{
   free(const_cast<clc_kernel_info *>(p->kernels));
   *p = {};
}

bool
clc_specialize_spirv(const clc_binary *in, const clc_parsed_spirv *info,
                     const clc_spirv_specialization_consts *consts, clc_binary *out)
{
   struct Value {
      uint32_t w[2];
      size_t n;
   };
   std::unordered_map<uint32_t, Value> values;   /* by the number the application uses */
   std::unordered_map<uint32_t, uint32_t> number; /* by id */
   for (unsigned i = 0; i < consts->num_specializations; i++) {
      const clc_spirv_specialization &c = consts->specializations[i];
      const auto *end = info->spec_constants + info->num_spec_constants;
      const auto *s = std::find_if(info->spec_constants, end, [&](auto &s) { return s.id == c.id; });
      Value v = {};
      if (s == end || !(v.n = literal(s->type, c.value, v.w)))
         return false;
      values[c.id] = v;
   }

   const clc_binary copy = {malloc(in->size), in->size};
   if (!copy.data)
      return false;
   memcpy(copy.data, in->data, in->size);
   const bool ok = Module(copy, nullptr).each(nullptr, [&](const Instruction &i) {
      uint32_t *w = const_cast<uint32_t *>(i.w);
      if (i.op == SpvOpFunction)
         return Module::stop;
      if (i.op == SpvOpDecorate && i.len == 4 && w[2] == SpvDecorationSpecId) {
         number.emplace(w[1], w[3]);
      } else if (i.op == SpvOpGroupDecorate && i.len > 2) {
         auto group = number.find(w[1]);
         if (group != number.end())
            for (size_t t = 2, n = group->second; t < i.len; t++)
               number.emplace(w[t], n);
      } else if (i.op == SpvOpSpecConstant || i.op == SpvOpSpecConstantTrue || i.op == SpvOpSpecConstantFalse) {
         auto id = i.len < 3 ? number.end() : number.find(w[2]);
         auto v = id == number.end() ? values.end() : values.find(id->second);
         if (v == values.end())
            return Module::go;
         if (i.op == SpvOpSpecConstant) {
            if (i.len != 3 + v->second.n)
               return Module::broken;
            std::copy(v->second.w, v->second.w + v->second.n, w + 3);
         } else {
            w[0] = 3u << SpvWordCountShift | (v->second.w[0] ? SpvOpSpecConstantTrue : SpvOpSpecConstantFalse);
         }
      }
      return Module::go;
   });
   if (ok)
      *out = copy;
   else
      free(copy.data);
   return ok;
}

void
clc_free_spirv(clc_binary *b)
{
   free(b->data);
   *b = {};
}
