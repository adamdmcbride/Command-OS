/*
 * SPDX-License-Identifier: MIT
 *
 * clc_compile_c_to_spirv() and clc_hash_compiler() without LLVM: they are in a library in the folder
 * CLC_MODULE_FOLDER next to this one, which is opened when a program is compiled and not before. The
 * folder can hold LLVM's libraries too.
 */
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <unistd.h>

#include "clc_module.h"

namespace {

const std::string &
folder()
{
   static const std::string path = [] {
      Dl_info info;
      if (!dladdr(reinterpret_cast<void *>(clc_has_compiler), &info) || !info.dli_fname)
         return std::string();
      const std::string self = info.dli_fname;
      const size_t slash = self.rfind('/');
      return (slash == self.npos ? "." : self.substr(0, slash)) + "/" CLC_MODULE_FOLDER "/";
   }();
   return path;
}

/* Never closed: LLVM does not survive that. */
const clc_module *
module(std::string *why = nullptr)
{
   static std::string error;
   static const clc_module *const m = []() -> const clc_module * {
      void *lib = dlopen((folder() + CLC_MODULE_NAME).c_str(), RTLD_NOW | RTLD_LOCAL);
      auto found = lib ? static_cast<const clc_module *>(dlsym(lib, "gallium_opencl_compiler")) : nullptr;
      if (!found) {
         const char *e = dlerror();
         error = e ? e : "unknown error";
      } else if (strcmp(found->build, CLC_MODULE_BUILD)) {
         error = CLC_MODULE_NAME " is of another build";
         found = nullptr;
      }
      return found;
   }();
   if (why)
      *why = error;
   return m;
}

/* Adds the build-id of a library without opening it as one. */
bool
add_build_id(const std::string &path, blake3_hasher *ctx)
{
   const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
   if (fd < 0)
      return false;
   bool found = false;
   ElfW(Ehdr) e;
   if (pread(fd, &e, sizeof(e), 0) == sizeof(e) && !memcmp(e.e_ident, ELFMAG, SELFMAG) &&
       e.e_phentsize == sizeof(ElfW(Phdr))) {
      for (unsigned i = 0; i < e.e_phnum && !found; i++) {
         ElfW(Phdr) p;
         if (pread(fd, &p, sizeof(p), e.e_phoff + i * sizeof(p)) != sizeof(p))
            break;
         if (p.p_type != PT_NOTE || p.p_filesz > 65536)
            continue;
         std::vector<char> notes(p.p_filesz);
         if (pread(fd, notes.data(), notes.size(), p.p_offset) != ssize_t(notes.size()))
            break;
         const size_t align = p.p_align == 8 ? 8 : 4;
         auto up = [align](size_t n) { return (n + align - 1) & ~(align - 1); };
         ElfW(Nhdr) n;
         for (size_t at = 0; at + sizeof(n) <= notes.size();) {
            memcpy(&n, &notes[at], sizeof(n));
            const size_t name = at + sizeof(n), id = at + up(sizeof(n) + size_t(n.n_namesz)), end = id + n.n_descsz;
            if (end > notes.size())
               break;
            if (n.n_type == NT_GNU_BUILD_ID && n.n_namesz == 4 && !memcmp(&notes[name], "GNU", 4) && n.n_descsz) {
               _mesa_blake3_update(ctx, &notes[id], n.n_descsz);
               found = true;
               break;
            }
            at = at + up(id - at + n.n_descsz);
         }
      }
   }
   close(fd);
   return found;
}

} // namespace

bool
clc_has_compiler(void)
{
   static const bool there = !access((folder() + CLC_MODULE_NAME).c_str(), R_OK);
   return there;
}

bool
clc_compile_c_to_spirv(const clc_compile_args *args, const clc_logger *log, clc_binary *out, struct set *dependencies)
{
   std::string why;
   const clc_module *m = module(&why);
   if (!m) {
      clc_error(log, "The compiler for OpenCL C cannot be opened: %s\n", why.c_str());
      return false;
   }
   if (!m->compile(args, log, out, dependencies))
      return false;
   if (clc_debug("dump_spirv"))
      clc_dump_spirv(out, stdout);
   return true;
}

/* If LLVM lies in the folder, the build-ids of what lies there say it all, and nothing has to be
 * opened. If it is the system's, only the open compiler can tell which one it got.
 */
bool
clc_hash_compiler(blake3_hasher *ctx)
{
   std::vector<std::string> names;
   if (DIR *d = opendir(folder().c_str())) {
      while (const dirent *f = readdir(d))
         if (strstr(f->d_name, ".so"))
            names.push_back(f->d_name);
      closedir(d);
   }
   std::sort(names.begin(), names.end());
   const bool own_llvm = std::any_of(names.begin(), names.end(), [](const std::string &n) { return !n.compare(0, 7, "libLLVM"); });
   if (!own_llvm) {
      const clc_module *m = module();
      return m && m->hash(ctx);
   }
   for (const std::string &n : names) {
      _mesa_blake3_update(ctx, n.c_str(), n.size() + 1);
      if (!add_build_id(folder() + n, ctx))
         return false;
   }
   return true;
}
