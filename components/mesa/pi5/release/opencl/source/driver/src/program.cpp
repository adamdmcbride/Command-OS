/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Programs: options, compile, link, binaries. Ported from rusticl core/program.rs, api/program.rs
 * and mesa/compiler/clc/spirv.rs.
 */
#include "kernel.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <thread>

#include "compiler/clc/clc_helpers.h"
#include "util/disk_cache.h"

/* --- SPIR-V --------------------------------------------------------------------------------- */

static unsigned
spirv_address_bits(const clc_binary &bin)
{
   const auto *w = static_cast<const uint32_t *>(bin.data);
   const size_t n = bin.size / 4;
   if (n < 6 || w[0] != 0x07230203)
      return 0;
   for (size_t i = 5; i < n && w[i] >> 16; i += w[i] >> 16) {
      constexpr uint32_t OpMemoryModel = 14;
      if ((w[i] & 0xffff) == OpMemoryModel && i + 1 < n)
         return w[i + 1] == 1 ? 32 : w[i + 1] == 2 ? 64 : 0;
   }
   return 0;
}

Ref<Spirv>
Spirv::adopt(clc_binary bin, bool parse)
{
   auto *s = new Spirv;
   s->bin = bin;
   s->address_bits = spirv_address_bits(bin);
   s->parsed = parse && clc_parse_spirv(&s->bin, nullptr, &s->info);
   return Ref<Spirv>::adopt(s);
}

Ref<Spirv>
Spirv::copy(const void *data, size_t size, bool parse)
{
   clc_binary bin = {malloc(size), size};
   if (!bin.data)
      return {};
   memcpy(bin.data, data, size);
   return adopt(bin, parse);
}

void
Spirv::destroy(Spirv *s)
{
   if (s->parsed)
      clc_free_parsed_spirv(&s->info);
   clc_free_spirv(&s->bin);
   delete s;
}

const clc_kernel_info *
Spirv::kernel(const char *name) const
{
   for (unsigned i = 0; parsed && i < info.num_kernels; i++)
      if (!strcmp(info.kernels[i].name, name))
         return &info.kernels[i];
   return nullptr;
}

/* --- options -------------------------------------------------------------------------------- */

/* Splits at white space outside of double quotes. A quote after a backslash is an ordinary one, as
 * in -DNAME=\"text\".
 */
static bool
split(const char *text, std::vector<std::string> *out)
{
   std::string word;
   bool quoted = false, any = false;
   for (const char *p = text;; p++) {
      if (!*p || (!quoted && strchr(" \t\r\n", *p))) {
         if (any)
            out->push_back(std::move(word));
         word.clear();
         any = false;
         if (!*p)
            return !quoted;
      } else if (*p == '"') {
         quoted = !quoted;
         any = true;
      } else {
         if (*p == '\\' && p[1] == '"')
            p++;
         word += *p;
         any = true;
      }
   }
}

static bool
one_of(const std::string &s, std::initializer_list<const char *> list)
{
   return std::any_of(list.begin(), list.end(), [&](const char *o) { return s == o; });
}

bool
BuildOptions::parse(const char *text)
{
   raw = text ? text : "";
   std::vector<std::string> words;
   if (!split(raw.c_str(), &words))
      return false;
   for (size_t i = 0; i < words.size(); i++) {
      const std::string &w = words[i];
      if (w == "-D" || w == "-I") {
         if (++i == words.size() || words[i].empty())
            return false;
         args.push_back(w);
         args.push_back(words[i]);
      } else if (!w.compare(0, 2, "-D") || !w.compare(0, 2, "-I")) {
         args.push_back(w);
      } else if (!w.compare(0, 10, "-cl-std=CL")) {
         static const struct {
            const char *name;
            cl_version v;
         } versions[] = {
            {"1.0", CL_MAKE_VERSION(1, 0, 0)}, {"1.1", CL_MAKE_VERSION(1, 1, 0)},
            {"1.2", CL_MAKE_VERSION(1, 2, 0)}, {"2.0", CL_MAKE_VERSION(2, 0, 0)},
            {"3.0", CL_MAKE_VERSION(3, 0, 0)}, {"3.1", CL_MAKE_VERSION(3, 1, 0)},
         };
         target = 0;
         for (auto &v : versions)
            if (w.compare(10, std::string::npos, v.name) == 0)
               target = v.v;
         if (!target)
            return false;
      } else if (w == "-cl-denorms-are-zero") {
         args.push_back("-fdenormal-fp-math=positive-zero");
      } else if (one_of(w, {"-cl-single-precision-constant",
                            "-cl-fp32-correctly-rounded-divide-sqrt", "-cl-opt-disable",
                            "-cl-strict-aliasing", "-cl-mad-enable", "-cl-no-signed-zeros",
                            "-cl-unsafe-math-optimizations", "-cl-finite-math-only",
                            "-cl-fast-relaxed-math", "-cl-uniform-work-group-size", "-w",
                            "-Werror", "-g", "-cl-kernel-arg-info", "-enable-link-options",
                            "-create-library"})) {
         library |= w == "-create-library";
         uniform |= w == "-cl-uniform-work-group-size";
         args.push_back(w);
      } else if (!w.empty() &&
                 /* Nothing to do for these. The last three are for other vendors' devices. */
                 !one_of(w, {"-cl-no-subgroup-ifp", "-cl-intel-256-GRF-per-thread",
                             "-cl-intel-greater-than-4GB-buffer-required",
                             "-qcom-accelerate-16-bit"})) {
         return false;
      }
   }
   return true;
}

bool
BuildOptions::parse_link(const char *text)
{
   raw = text ? text : "";
   std::vector<std::string> words;
   if (!split(raw.c_str(), &words))
      return false;
   for (const std::string &w : words) {
      if (w == "-create-library")
         library = true;
      else if (!one_of(w, {"-enable-link-options", "-cl-denorms-are-zero", "-cl-no-signed-zeros",
                           "-cl-unsafe-math-optimizations", "-cl-finite-math-only",
                           "-cl-fast-relaxed-math", "-cl-no-subgroup-ifp"}))
         return false;
   }
   return true;
}

static std::vector<std::string>
clang_args(const Device *d, const BuildOptions &o)
{
   auto number = [](cl_version v) {
      return std::to_string(CL_VERSION_MAJOR(v)) + std::to_string(CL_VERSION_MINOR(v)) + "0";
   };
   std::vector<std::string> args = o.args;
   args.push_back("-D__OPENCL_VERSION__=" + number(d->version));

   const cl_version v = o.target ? o.target : d->clc_version;
   if (v < CL_MAKE_VERSION(3, 1, 0)) {
      args.push_back("-cl-std=CL" + std::to_string(CL_VERSION_MAJOR(v)) + "." +
                     std::to_string(CL_VERSION_MINOR(v)));
   } else {
      /* 3.1 adds nothing that clang does not have, but clang may not know the number yet. */
      args.push_back("-cl-std=CL3.0");
      args.push_back("-U__OPENCL_C_VERSION__");
      args.push_back("-D__OPENCL_C_VERSION__=" + number(v));
      args.push_back("-DCL_VERSION_3_1=310");
   }
   return args;
}

/* --- compile and link ----------------------------------------------------------------------- */

static void
log_message(void *priv, const char *msg)
{
   if (msg)
      static_cast<std::string *>(priv)->append(msg);
}

struct Header {
   std::string name;
   Ref<Program> program;
};

struct CacheKey {
   std::string bytes;
   void add(const void *p, size_t n)
   {
      /* With the length, so that no two inputs give the same bytes. */
      const uint64_t len = n;
      bytes.append(reinterpret_cast<const char *>(&len), sizeof(len));
      bytes.append(static_cast<const char *>(p), n);
   }
   void add(const std::string &s) { add(s.data(), s.size()); }
};

static Ref<Spirv>
compile_source(Device *d, const Program *p, const BuildOptions &opt,
               const std::vector<Header> &headers, std::string *log)
{
   const std::vector<std::string> args = clang_args(d, opt);
   const clc_optional_features features = d->compiler_features();
   std::vector<const char *> ext = d->spirv_extensions;
   ext.push_back(nullptr);

   /* Files of the system can change without our knowledge. */
   const bool includes = std::any_of(args.begin(), args.end(), [](const std::string &a) {
      return !a.compare(0, 2, "-I");
   });
   disk_cache *cache = includes ? nullptr : compiler_cache();
   cache_key key;
   if (cache) {
      CacheKey k;
      k.add(p->source);
      for (const std::string &a : args)
         k.add(a);
      k.add("", 0);
      for (const Header &h : headers) {
         k.add(h.name);
         k.add(h.program->source);
      }
      k.add("", 0);
      for (const char *e : d->spirv_extensions)
         k.add(e, strlen(e));
      k.add(&features, sizeof(features));
      const cl_uint bits = d->compute().address_bits;
      k.add(&bits, sizeof(bits));
      disk_cache_compute_key(cache, k.bytes.data(), k.bytes.size(), key);

      size_t size = 0;
      if (void *data = disk_cache_get(cache, key, &size))
         return Spirv::adopt({data, size}, false);
   }

   std::vector<const char *> argv;
   for (const std::string &a : args)
      argv.push_back(a.c_str());
   std::vector<clc_named_value> hdr;
   for (const Header &h : headers)
      hdr.push_back({h.name.c_str(), h.program->source.c_str()});

   if (debug().clc) {
      fprintf(stderr, "OpenCL C for %s, arguments:", d->screen->get_name(d->screen));
      for (const char *a : argv)
         fprintf(stderr, " %s", a);
      fprintf(stderr, "\n%s\n", p->source.c_str());
   }

   clc_compile_args c = {};
   c.headers = hdr.data();
   c.num_headers = hdr.size();
   c.source = {"input.cl", p->source.c_str()};
   c.args = argv.data();
   c.num_args = argv.size();
   c.spirv_version = CLC_SPIRV_VERSION_MAX;
   c.features = features;
   c.allowed_spirv_extensions = ext.data();
   c.address_bits = d->compute().address_bits;

   const clc_logger logger = {log, log_message, log_message};
   clc_binary bin = {};
   if (!clc_compile_c_to_spirv(&c, &logger, &bin, nullptr))
      return {};
   if (cache)
      disk_cache_put(cache, key, bin.data, bin.size, nullptr);
   return Spirv::adopt(bin, false);
}

static bool
validate(const Device *d, const Spirv &s, std::string *log)
{
   const clc_validator_options opt = {(uint32_t)d->param_max_size()};
   const clc_logger logger = {log, log_message, log_message};
   return clc_validate_spirv(&s.bin, &logger, &opt);
}

static void
compile(Device *d, const Program *p, const BuildOptions &opt, const std::vector<Header> &headers,
        const std::vector<clc_spirv_specialization> &consts, DeviceBuild *b)
{
   b->options = opt.raw;
   b->uniform_groups = opt.uniform;
   if (p->kind == Program::Kind::source) {
      /* Groups may differ in size from OpenCL C 2.0 on. */
      b->uniform_groups |= opt.target < CL_MAKE_VERSION(2, 0, 0);
      b->spirv = compile_source(d, p, opt, headers, &b->log);
      if (b->spirv && debug().validate && !validate(d, *b->spirv, &b->log))
         b->spirv = {};
   } else {
      const clc_spirv_specialization_consts c = {consts.data(), (unsigned)consts.size()};
      clc_binary bin = {};
      if (!p->il->parsed || !clc_specialize_spirv(&p->il->bin, &p->il->info, &c, &bin)) {
         b->log = "Failed to specialize SPIR-V";
      } else {
         b->spirv = Spirv::adopt(bin, false);
         if (!debug().allow_invalid && !validate(d, *b->spirv, &b->log))
            b->spirv = {};
      }
   }
   b->status = b->spirv ? CL_BUILD_SUCCESS : CL_BUILD_ERROR;
   b->type = b->spirv ? CL_PROGRAM_BINARY_TYPE_COMPILED_OBJECT : CL_PROGRAM_BINARY_TYPE_NONE;
}

static void
finish_executable(Device *d, DeviceBuild *b)
{
   /* Wider than the device is possible (nir_narrow_global_addresses), narrower would cut off its addresses. */
   const unsigned bits = b->spirv->address_bits;
   const bool narrow = bits && bits < d->compute().address_bits;
   if (const char *err = narrow ? "The program has 32-bit addresses, the device has 64-bit addresses"
                                : compile_kernels(d, b)) {
      b->status = CL_BUILD_ERROR;
      b->log += narrow ? "" : "Internal compilation error: ";
      b->log += err;
      b->kernels.clear();
      b->globals_size = 0;
   }
}

static void
link(Device *d, const std::vector<Ref<Spirv>> &in, bool library, bool check, DeviceBuild *b)
{
   std::vector<const clc_binary *> objs;
   for (const Ref<Spirv> &s : in)
      objs.push_back(&s->bin);
   const clc_linker_args args = {objs.data(), (unsigned)objs.size(), library};
   const clc_logger logger = {&b->log, log_message, log_message};
   clc_binary bin = {};
   b->spirv = {};
   if (clc_link_spirv(&args, &logger, &bin))
      b->spirv = Spirv::adopt(bin, !library);
   if (b->spirv && check && !validate(d, *b->spirv, &b->log))
      b->spirv = {};

   b->status = b->spirv ? CL_BUILD_SUCCESS : CL_BUILD_ERROR;
   b->type = !b->spirv ? CL_PROGRAM_BINARY_TYPE_NONE
             : library ? CL_PROGRAM_BINARY_TYPE_LIBRARY
                       : CL_PROGRAM_BINARY_TYPE_EXECUTABLE;
   if (b->spirv && !library)
      finish_executable(d, b);
}

/* --- threads for builds --------------------------------------------------------------------- */

/* All builds run here: clang needs more stack than the application's threads may have. */
struct BuildPool {
   std::mutex m;
   std::condition_variable work, idle;
   std::deque<std::function<void()>> jobs;
   unsigned threads = 0, running = 0, waiting = 0;
   const unsigned max = std::max(std::thread::hardware_concurrency() / 2, 1u);
   bool stop = false;
   static thread_local bool inside;

   static BuildPool &get()
   {
      static BuildPool *p = [] {
         auto *n = new BuildPool;
         /* The compiler's own objects go away right after this. */
         atexit([] {
            BuildPool &b = get();
            std::unique_lock<std::mutex> l(b.m);
            b.stop = true;
            if (!inside)
               b.idle.wait(l, [&] { return !b.running; });
         });
         return n;
      }();
      return *p;
   }

   void add(std::function<void()> job)
   {
      std::lock_guard<std::mutex> l(m);
      jobs.push_back(std::move(job));
      if (waiting < jobs.size() && threads < max) {
         threads++;
         std::thread([this] { run(); }).detach();
      }
      work.notify_one();
   }

   void run()
   {
      inside = true;
      std::unique_lock<std::mutex> l(m);
      for (;;) {
         waiting++;
         work.wait(l, [&] { return !jobs.empty() && !stop; });
         waiting--;
         auto job = std::move(jobs.front());
         jobs.pop_front();
         running++;
         l.unlock();
         job();
         job = nullptr;
         l.lock();
         if (!--running)
            idle.notify_all();
      }
   }
};
thread_local bool BuildPool::inside;

struct Done {
   std::mutex m;
   std::condition_variable cv;
   bool done = false;
};

using ProgramCallback = void(CL_CALLBACK *)(cl_program, void *);

/* One build: which devices, how, and what happens at the end. */
struct Job {
   Ref<Program> program;
   std::vector<Device *> devices;
   ProgramCallback fn;
   void *data;

   /* work fills in the build of one device. Returns whether all succeeded; with a callback the
    * answer comes later and this returns true.
    */
   bool start(std::function<void(Device *, DeviceBuild *)> work)
   {
      if (fn) {
         BuildPool::get().add([job = *this, work = std::move(work)] {
            job.run(work);
            job.fn(job.program.get(), job.data);
         });
         return true;
      }
      if (BuildPool::inside) /* called from a callback */
         return run(work);
      bool ok = false;
      Done d;
      BuildPool::get().add([&] {
         ok = run(work);
         std::lock_guard<std::mutex> l(d.m);
         d.done = true;
         d.cv.notify_all();
      });
      std::unique_lock<std::mutex> l(d.m);
      d.cv.wait(l, [&] { return d.done; });
      return ok;
   }

   bool run(const std::function<void(Device *, DeviceBuild *)> &work) const
   {
      bool ok = true;
      for (Device *d : devices) {
         DeviceBuild b;
         work(d, &b);
         ok &= b.status == CL_BUILD_SUCCESS;
         if (debug().program && !b.log.empty())
            fprintf(stderr, "%s\n", b.log.c_str());
         std::lock_guard<std::mutex> l(program->m);
         std::swap(program->builds[program->index(d)], b);
      }
      return ok;
   }
};

/* --- the object ----------------------------------------------------------------------------- */

void
_cl_program::destroy(_cl_program *p)
{
   p->type = ObjType::dead;
   delete p;
}

int
_cl_program::index(const Device *d) const
{
   for (size_t i = 0; i < devices.size(); i++)
      if (devices[i] == d)
         return i;
   return -1;
}

std::vector<std::string>
_cl_program::kernel_names() const
{
   std::vector<std::string> names;
   for (const DeviceBuild &b : builds)
      if (b.status == CL_BUILD_SUCCESS)
         for (const Ref<KernelCode> &k : b.kernels)
            names.push_back(k->name);
   std::sort(names.begin(), names.end());
   names.erase(std::unique(names.begin(), names.end()), names.end());
   return names;
}

static cl_program
program_fail(cl_int err, cl_int *ret)
{
   if (ret)
      *ret = err;
   return nullptr;
}

static cl_program
program_ok(Program *p, cl_int *ret)
{
   if (ret)
      *ret = CL_SUCCESS;
   return p;
}

cl_program CL_API_CALL
clCreateProgramWithSource(cl_context c, cl_uint n, const char **strings, const size_t *lengths,
                          cl_int *ret)
{
   if (!valid(c))
      return program_fail(CL_INVALID_CONTEXT, ret);
   if (!n || !strings || std::find(strings, strings + n, nullptr) != strings + n)
      return program_fail(CL_INVALID_VALUE, ret);
   auto *p = new Program(c, Program::Kind::source, c->devices);
   for (cl_uint i = 0; i < n; i++) {
      /* A NUL ends the string also if the given length goes on. */
      if (lengths && lengths[i])
         p->source.append(strings[i], strnlen(strings[i], lengths[i]));
      else
         p->source.append(strings[i]);
   }
   return program_ok(p, ret);
}

cl_program CL_API_CALL
clCreateProgramWithIL(cl_context c, const void *il, size_t size, cl_int *ret)
{
   if (!valid(c))
      return program_fail(CL_INVALID_CONTEXT, ret);
   if (!il || !size)
      return program_fail(CL_INVALID_VALUE, ret);
   Ref<Spirv> s = Spirv::copy(il, size, true);
   if (!s)
      return program_fail(CL_OUT_OF_HOST_MEMORY, ret);
   auto *p = new Program(c, Program::Kind::il, c->devices);
   p->il = std::move(s);
   return program_ok(p, ret);
}

/* The same format as rusticl's, so that programs find what they have stored. Little endian. */
struct BinaryHeader {
   char magic[8];
   uint32_t version, name_size, spirv_size, type;
};
static_assert(sizeof(BinaryHeader) == 24, "");
static constexpr char BINARY_MAGIC[8] = "rusticl";

static uint32_t
le32(uint32_t v)
{
   return UTIL_ARCH_LITTLE_ENDIAN ? v : __builtin_bswap32(v);
}

static cl_int
read_binary(const Device *d, const unsigned char *data, size_t size, DeviceBuild *b)
{
   if (!data || !size)
      return CL_INVALID_VALUE;
   BinaryHeader h;
   if (size < sizeof(h))
      return CL_INVALID_BINARY;
   memcpy(&h, data, sizeof(h));
   const uint32_t name_size = le32(h.name_size), spirv_size = le32(h.spirv_size);
   const uint32_t type = le32(h.type);
   const char *name = d->screen->get_name(d->screen);
   if (memcmp(h.magic, BINARY_MAGIC, sizeof(h.magic)) || le32(h.version) != 1 || !spirv_size ||
       (uint64_t)name_size + spirv_size > size - sizeof(h) || name_size != strlen(name) ||
       memcmp(data + sizeof(h), name, name_size) ||
       (type != CL_PROGRAM_BINARY_TYPE_COMPILED_OBJECT && type != CL_PROGRAM_BINARY_TYPE_LIBRARY &&
        type != CL_PROGRAM_BINARY_TYPE_EXECUTABLE))
      return CL_INVALID_BINARY;
   b->spirv = Spirv::copy(data + sizeof(h) + name_size, spirv_size, true);
   if (!b->spirv)
      return CL_OUT_OF_HOST_MEMORY;
   b->type = type;
   b->status = CL_BUILD_SUCCESS;
   return CL_SUCCESS;
}

/* device_list and num_devices as all functions take them. */
static cl_int
device_list(cl_uint n, const cl_device_id *list, std::vector<Device *> *out)
{
   if (!n != !list)
      return CL_INVALID_VALUE;
   for (cl_uint i = 0; i < n; i++) {
      if (!valid(list[i]))
         return CL_INVALID_DEVICE;
      if (std::find(out->begin(), out->end(), list[i]) == out->end())
         out->push_back(list[i]);
   }
   return CL_SUCCESS;
}

cl_program CL_API_CALL
clCreateProgramWithBinary(cl_context c, cl_uint n, const cl_device_id *list, const size_t *sizes,
                          const unsigned char **data, cl_int *status, cl_int *ret)
{
   if (!valid(c))
      return program_fail(CL_INVALID_CONTEXT, ret);
   std::vector<Device *> devs;
   if (cl_int err = device_list(n, list, &devs))
      return program_fail(err, ret);
   if (!n || !sizes || !data || devs.size() != n)
      return program_fail(CL_INVALID_VALUE, ret);
   for (Device *d : devs)
      if (c->device_index(d) < 0)
         return program_fail(CL_INVALID_DEVICE, ret);

   auto p = Ref<Program>::adopt(new Program(c, Program::Kind::binary, devs));
   cl_int first = CL_SUCCESS;
   for (cl_uint i = 0; i < n; i++) {
      const cl_int err = read_binary(devs[i], data[i], sizes[i], &p->builds[i]);
      if (status)
         status[i] = err;
      if (!first)
         first = err;
   }
   if (first)
      return program_fail(first, ret);

   /* Kernels can be created without a call to clBuildProgram. */
   std::vector<Ref<Spirv>> spirv;
   Job{p, devs, nullptr, nullptr}.start([&](Device *d, DeviceBuild *b) {
      {
         std::lock_guard<std::mutex> l(p->m);
         *b = p->builds[p->index(d)];
      }
      if (b->type == CL_PROGRAM_BINARY_TYPE_EXECUTABLE)
         finish_executable(d, b);
   });
   return program_ok(ref(p.get()), ret);
}

cl_int CL_API_CALL
clRetainProgram(cl_program p)
{
   return valid(p) ? api_retain(p) : CL_INVALID_PROGRAM;
}

cl_int CL_API_CALL
clReleaseProgram(cl_program p)
{
   cl_uint left;
   if (!valid(p))
      return CL_INVALID_PROGRAM;
   if (cl_int err = api_release(p, &left))
      return err;
   if (!left)
      unref(p);
   return CL_SUCCESS;
}

/* --- clBuildProgram, clCompileProgram, clLinkProgram ---------------------------------------- */

/* The checks that builds and compiles share, and the claim: from here on the program is in
 * progress for these devices.
 */
static cl_int
claim(Program *p, const std::vector<Device *> &devs, std::vector<clc_spirv_specialization> *consts)
{
   std::lock_guard<std::mutex> l(p->m);
   if (p->kernels)
      return CL_INVALID_OPERATION;
   for (Device *d : devs)
      if (p->builds[p->index(d)].status == CL_BUILD_IN_PROGRESS)
         return CL_INVALID_OPERATION;
   for (Device *d : devs)
      p->builds[p->index(d)].status = CL_BUILD_IN_PROGRESS;
   *consts = p->spec_constants;
   return CL_SUCCESS;
}

static cl_int
program_devices(const Program *p, cl_uint n, const cl_device_id *list, ProgramCallback fn,
                void *data, std::vector<Device *> *devs)
{
   if (cl_int err = device_list(n, list, devs))
      return err;
   for (Device *d : *devs)
      if (p->index(d) < 0)
         return CL_INVALID_DEVICE;
   if (devs->empty())
      *devs = p->devices;
   return !fn && data ? CL_INVALID_VALUE : CL_SUCCESS;
}

cl_int CL_API_CALL
clBuildProgram(cl_program p, cl_uint n, const cl_device_id *list, const char *options,
               ProgramCallback fn, void *data)
{
   if (!valid(p))
      return CL_INVALID_PROGRAM;
   std::vector<Device *> devs;
   if (cl_int err = program_devices(p, n, list, fn, data, &devs))
      return err;
   if (p->kind == Program::Kind::linked)
      return CL_INVALID_OPERATION;
   BuildOptions opt;
   const bool options_ok = opt.parse(options);
   /* What a binary program holds. The claim must not change it if it cannot be built. */
   std::vector<DeviceBuild> old;
   if (p->kind == Program::Kind::binary) {
      std::lock_guard<std::mutex> l(p->m);
      old = p->builds;
      for (Device *d : devs)
         if (!old[p->index(d)].spirv && old[p->index(d)].status != CL_BUILD_IN_PROGRESS)
            return CL_INVALID_BINARY;
   }
   if (!options_ok) {
      std::lock_guard<std::mutex> l(p->m);
      return p->kernels ? CL_INVALID_OPERATION : CL_INVALID_BUILD_OPTIONS;
   }
   if (p->kind == Program::Kind::source && !clc_has_compiler())
      return CL_COMPILER_NOT_AVAILABLE;
   std::vector<clc_spirv_specialization> consts;
   if (cl_int err = claim(p, devs, &consts))
      return err;

   const cl_program_binary_type want =
      opt.library ? CL_PROGRAM_BINARY_TYPE_LIBRARY : CL_PROGRAM_BINARY_TYPE_EXECUTABLE;
   const bool ok = Job{Ref<Program>(p), devs, fn, data}.start(
      [p, opt, consts, old, want](Device *d, DeviceBuild *b) {
         if (p->kind == Program::Kind::binary) {
            *b = old[p->index(d)];
            b->options = opt.raw;
            b->uniform_groups = opt.uniform;
            if (b->type == want && b->status == CL_BUILD_SUCCESS)
               return; /* nothing left to do */
            b->log.clear();
            b->kernels.clear();
         } else {
            compile(d, p, opt, {}, consts, b);
            if (!b->spirv)
               return;
         }
         link(d, {b->spirv}, opt.library, false, b);
      });
   return ok ? CL_SUCCESS : CL_BUILD_PROGRAM_FAILURE;
}

cl_int CL_API_CALL
clCompileProgram(cl_program p, cl_uint n, const cl_device_id *list, const char *options,
                 cl_uint nh, const cl_program *hdr, const char **names, ProgramCallback fn,
                 void *data)
{
   if (!valid(p))
      return CL_INVALID_PROGRAM;
   std::vector<Device *> devs;
   if (cl_int err = program_devices(p, n, list, fn, data, &devs))
      return err;
   if (!nh != !hdr || !nh != !names)
      return CL_INVALID_VALUE;
   std::vector<Header> headers;
   for (cl_uint i = 0; i < nh && p->kind != Program::Kind::il; i++) {
      if (!valid(hdr[i]))
         return CL_INVALID_PROGRAM;
      if (hdr[i]->kind != Program::Kind::source)
         return CL_INVALID_OPERATION;
      if (hdr[i]->ctx.get() != p->ctx.get())
         return CL_INVALID_CONTEXT;
      if (!names[i])
         return CL_INVALID_VALUE;
      headers.push_back({names[i], Ref<Program>(hdr[i])});
   }
   if (p->kind != Program::Kind::source && p->kind != Program::Kind::il)
      return CL_INVALID_OPERATION;
   BuildOptions opt;
   if (!opt.parse(options)) {
      std::lock_guard<std::mutex> l(p->m);
      return p->kernels ? CL_INVALID_OPERATION : CL_INVALID_COMPILER_OPTIONS;
   }
   if (p->kind == Program::Kind::source && !clc_has_compiler())
      return CL_COMPILER_NOT_AVAILABLE;
   std::vector<clc_spirv_specialization> consts;
   if (cl_int err = claim(p, devs, &consts))
      return err;
   const bool ok = Job{Ref<Program>(p), devs, fn, data}.start(
      [p, opt, headers, consts](Device *d, DeviceBuild *b) {
         compile(d, p, opt, headers, consts, b);
      });
   return ok ? CL_SUCCESS : CL_COMPILE_PROGRAM_FAILURE;
}

cl_program CL_API_CALL
clLinkProgram(cl_context c, cl_uint n, const cl_device_id *list, const char *options, cl_uint ni,
              const cl_program *in, ProgramCallback fn, void *data, cl_int *ret)
{
   if (!valid(c))
      return program_fail(CL_INVALID_CONTEXT, ret);
   std::vector<Device *> devs;
   if (cl_int err = device_list(n, list, &devs))
      return program_fail(err, ret);
   if (devs.empty())
      devs = c->devices;
   if (!ni || !in)
      return program_fail(CL_INVALID_VALUE, ret);
   for (cl_uint i = 0; i < ni; i++)
      if (!valid(in[i]))
         return program_fail(CL_INVALID_PROGRAM, ret);
   if (!fn && data)
      return program_fail(CL_INVALID_VALUE, ret);
   for (Device *d : devs)
      if (c->device_index(d) < 0)
         return program_fail(CL_INVALID_DEVICE, ret);
   for (cl_uint i = 0; i < ni; i++)
      if (in[i]->ctx.get() != c)
         return program_fail(CL_INVALID_CONTEXT, ret);

   /* All inputs must be built for all devices, and for each device either all of them are objects
    * and libraries or none is.
    */
   std::vector<std::vector<Ref<Spirv>>> spirv(devs.size());
   for (size_t k = 0; k < devs.size(); k++) {
      cl_uint objects = 0;
      for (cl_uint i = 0; i < ni; i++) {
         std::lock_guard<std::mutex> l(in[i]->m);
         const int at = in[i]->index(devs[k]);
         if (at < 0 || in[i]->builds[at].status != CL_BUILD_SUCCESS || !in[i]->builds[at].spirv)
            return program_fail(CL_INVALID_OPERATION, ret);
         const DeviceBuild &b = in[i]->builds[at];
         objects += b.type == CL_PROGRAM_BINARY_TYPE_COMPILED_OBJECT ||
                    b.type == CL_PROGRAM_BINARY_TYPE_LIBRARY;
         spirv[k].push_back(b.spirv);
      }
      if (objects && objects != ni)
         return program_fail(CL_INVALID_OPERATION, ret);
   }
   BuildOptions opt;
   if (!opt.parse_link(options))
      return program_fail(CL_INVALID_LINKER_OPTIONS, ret);

   auto p = Ref<Program>::adopt(new Program(c, Program::Kind::linked, devs));
   for (DeviceBuild &b : p->builds)
      b.status = CL_BUILD_IN_PROGRESS;
   Program *raw = ref(p.get()); /* the application's reference */
   const bool ok =
      Job{p, devs, fn, data}.start([raw, opt, spirv](Device *d, DeviceBuild *b) {
         b->options = opt.raw;
         link(d, spirv[raw->index(d)], opt.library, debug().validate, b);
      });
   if (ret)
      *ret = ok ? CL_SUCCESS : CL_LINK_PROGRAM_FAILURE;
   return raw;
}

/* --- specialization constants --------------------------------------------------------------- */

static size_t
spec_constant_size(clc_spec_constant_type t)
{
   switch (t) {
   case CLC_SPEC_CONSTANT_BOOL:
   case CLC_SPEC_CONSTANT_INT8:
   case CLC_SPEC_CONSTANT_UINT8:
      return 1;
   case CLC_SPEC_CONSTANT_HALF:
   case CLC_SPEC_CONSTANT_INT16:
   case CLC_SPEC_CONSTANT_UINT16:
      return 2;
   case CLC_SPEC_CONSTANT_FLOAT:
   case CLC_SPEC_CONSTANT_INT32:
   case CLC_SPEC_CONSTANT_UINT32:
      return 4;
   case CLC_SPEC_CONSTANT_DOUBLE:
   case CLC_SPEC_CONSTANT_INT64:
   case CLC_SPEC_CONSTANT_UINT64:
      return 8;
   case CLC_SPEC_CONSTANT_UNKNOWN:
      break;
   }
   return 0;
}

/* Nothing calls destructors of program-scope objects, so there is no time for the callback. */
cl_int CL_API_CALL
clSetProgramReleaseCallback(cl_program p, void(CL_CALLBACK *fn)(cl_program, void *), void *)
{
   if (!valid(p))
      return CL_INVALID_PROGRAM;
   return fn ? CL_INVALID_OPERATION : CL_INVALID_VALUE;
}

/* No device has built-in kernels, so every name is wrong. */
cl_program CL_API_CALL
clCreateProgramWithBuiltInKernels(cl_context c, cl_uint n, const cl_device_id *list, const char *,
                                  cl_int *ret)
{
   cl_int err = !valid(c) ? CL_INVALID_CONTEXT : CL_INVALID_VALUE;
   for (cl_uint i = 0; err == CL_INVALID_VALUE && list && i < n; i++)
      if (!valid(list[i]) || c->device_index(list[i]) < 0)
         err = CL_INVALID_DEVICE;
   if (ret)
      *ret = err;
   return nullptr;
}

cl_int CL_API_CALL
clSetProgramSpecializationConstant(cl_program p, cl_uint id, size_t size, const void *value)
{
   if (!valid(p) || p->kind != Program::Kind::il)
      return CL_INVALID_PROGRAM;
   const clc_parsed_spec_constant *found = nullptr;
   for (unsigned i = 0; p->il->parsed && i < p->il->info.num_spec_constants; i++)
      if (p->il->info.spec_constants[i].id == id)
         found = &p->il->info.spec_constants[i];
   if (!found)
      return CL_INVALID_SPEC_ID;
   if (!value || !size || size != spec_constant_size(found->type))
      return CL_INVALID_VALUE;

   clc_spirv_specialization s = {};
   s.id = id;
   memcpy(&s.value, value, size);
   if (found->type == CLC_SPEC_CONSTANT_BOOL)
      s.value.b = *static_cast<const uint8_t *>(value) != 0;
   std::lock_guard<std::mutex> l(p->m);
   for (clc_spirv_specialization &o : p->spec_constants) {
      if (o.id == id) {
         o = s;
         return CL_SUCCESS;
      }
   }
   p->spec_constants.push_back(s);
   return CL_SUCCESS;
}

/* --- queries -------------------------------------------------------------------------------- */

static cl_int
binaries_info(const Program *p, const Info &out)
{
   const size_t n = p->devices.size() * sizeof(unsigned char *);
   if (out.value) {
      if (out.size < n)
         return CL_INVALID_VALUE;
      auto **to = static_cast<unsigned char **>(out.value);
      for (size_t i = 0; i < p->devices.size(); i++) {
         const DeviceBuild &b = p->builds[i];
         if (!to[i] || !b.spirv)
            continue;
         const char *name = p->devices[i]->screen->get_name(p->devices[i]->screen);
         BinaryHeader h = {{}, le32(1), le32(strlen(name)), le32(b.spirv->bin.size), le32(b.type)};
         memcpy(h.magic, BINARY_MAGIC, sizeof(h.magic));
         memcpy(to[i], &h, sizeof(h));
         memcpy(to[i] + sizeof(h), name, strlen(name));
         memcpy(to[i] + sizeof(h) + strlen(name), b.spirv->bin.data, b.spirv->bin.size);
      }
   }
   if (out.size_ret)
      *out.size_ret = n;
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clGetProgramInfo(cl_program p, cl_program_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(p))
      return CL_INVALID_PROGRAM;
   std::lock_guard<std::mutex> l(p->m);
   switch (name) {
   case CL_PROGRAM_NUM_KERNELS:
   case CL_PROGRAM_KERNEL_NAMES:
   case CL_PROGRAM_SCOPE_GLOBAL_CTORS_PRESENT:
   case CL_PROGRAM_SCOPE_GLOBAL_DTORS_PRESENT: {
      if (std::none_of(p->builds.begin(), p->builds.end(),
                       [](const DeviceBuild &b) { return b.status == CL_BUILD_SUCCESS; }))
         return CL_INVALID_PROGRAM_EXECUTABLE;
      if (name == CL_PROGRAM_SCOPE_GLOBAL_CTORS_PRESENT ||
          name == CL_PROGRAM_SCOPE_GLOBAL_DTORS_PRESENT)
         return out.flag(false);
      const auto names = p->kernel_names();
      if (name == CL_PROGRAM_NUM_KERNELS)
         return out.put<size_t>(names.size());
      std::string s;
      for (const std::string &k : names)
         s += (s.empty() ? "" : ";") + k;
      return out.str(s.c_str());
   }
   case CL_PROGRAM_BINARIES:
      return binaries_info(p, out);
   case CL_PROGRAM_BINARY_SIZES: {
      std::vector<size_t> sizes;
      for (size_t i = 0; i < p->devices.size(); i++) {
         pipe_screen *s = p->devices[i]->screen;
         const Ref<Spirv> &b = p->builds[i].spirv;
         sizes.push_back(b ? sizeof(BinaryHeader) + strlen(s->get_name(s)) + b->bin.size : 0);
      }
      return out.array(sizes);
   }
   case CL_PROGRAM_CONTEXT:
      return out.put<cl_context>(p->ctx.get());
   case CL_PROGRAM_DEVICES:
      return out.array(p->devices);
   case CL_PROGRAM_NUM_DEVICES:
      return out.put<cl_uint>(p->devices.size());
   case CL_PROGRAM_REFERENCE_COUNT:
      return out.put<cl_uint>(p->api_refs);
   case CL_PROGRAM_SOURCE:
      return out.str(p->source.c_str());
   case CL_PROGRAM_IL:
      return p->il ? out.bytes(p->il->bin.data, p->il->bin.size) : out.none();
   default:
      return CL_INVALID_VALUE;
   }
}

cl_int CL_API_CALL
clGetProgramBuildInfo(cl_program p, cl_device_id d, cl_program_build_info name, size_t size,
                      void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(p))
      return CL_INVALID_PROGRAM;
   if (!valid(d) || p->index(d) < 0)
      return CL_INVALID_DEVICE;
   std::lock_guard<std::mutex> l(p->m);
   const DeviceBuild &b = p->builds[p->index(d)];
   switch (name) {
   case CL_PROGRAM_BUILD_STATUS:
      return out.put(b.status);
   case CL_PROGRAM_BUILD_OPTIONS:
      return out.str(b.options.c_str());
   case CL_PROGRAM_BUILD_LOG:
      return out.str(b.log.c_str());
   case CL_PROGRAM_BINARY_TYPE:
      return out.put(b.type);
   case CL_PROGRAM_BUILD_GLOBAL_VARIABLE_TOTAL_SIZE:
      return out.put(b.globals_size);
   default:
      return CL_INVALID_VALUE;
   }
}
