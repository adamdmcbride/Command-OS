// SPDX-License-Identifier: MIT
// No-device check for the optional OpenCL loader entry. The vendor has no code
// in the entry library. Every OpenCL function must resolve in Rusticl itself.
#include "defaults.hpp"
#include <cstdio>
#include <dlfcn.h>
#include <link.h>
#include <string>
#include <sys/stat.h>
#include <cerrno>

static const char *files[] = {"libRusticlOpenCL.so.1", "libLLVM.so.19.1",
    "libclang-cpp.so.19.1", "libLLVMSPIRVLib.so.19.1", "libedit.so.2",
    "libtinfo.so.6", "libxml2.so.2", "libz3.so.4", "command-rusticl.so"};
struct Seen {
    struct stat expected{};
    unsigned count=0;
    static int object(dl_phdr_info *info, size_t, void *data) {
        auto &entry=*static_cast<Seen*>(data);
        struct stat actual{};
        if (info->dlpi_name && !stat(info->dlpi_name,&actual) &&
            entry.expected.st_dev==actual.st_dev && entry.expected.st_ino==actual.st_ino)
            ++entry.count;
        return 0;
    }
};
int main() {
    const std::string base="/opt/command-os/rusticl-de4ef02374f7/lib/";
    if (!no_overrides() || !access("/dev/dri",F_OK) || errno!=ENOENT) return 1;
    void *entry=dlopen((base+"command-rusticl.so").c_str(),RTLD_NOW|RTLD_LOCAL);
    if (!entry) { std::fprintf(stderr,"%s\n",dlerror()); return 2; }
    for (const char *name:files) {
        Seen verify;
        if (lstat((base+name).c_str(),&verify.expected) || !S_ISREG(verify.expected.st_mode)) return 3;
        dl_iterate_phdr(Seen::object,&verify);
        if (verify.count!=1) { std::fprintf(stderr,"map %s count=%u\n",name,verify.count); return 4; }
    }
    for (const char *symbol:{"clIcdGetPlatformIDsKHR","clGetExtensionFunctionAddress","clGetPlatformInfo"}) {
        void *f=dlsym(entry,symbol);
        Dl_info origin{};
        if (!f || !dladdr(f,&origin) || !origin.dli_fname || base+files[0]!=origin.dli_fname) {
            std::fprintf(stderr,"wrong provider %s\n",symbol);
            return 5;
        }
    }
    if (dlclose(entry)) return 6;
    std::puts("DIRECT_LOOKUP_OK objects=9 rusticl_exports=3");
}
