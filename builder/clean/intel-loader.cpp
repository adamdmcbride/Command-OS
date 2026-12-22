// Exercise the SteamOS dynamic linker without opening a display or a GPU.
// Run once per target ABI with the ordinary system loader cache.
#define _FILE_OFFSET_BITS 64
#include <dlfcn.h>
#include <sys/stat.h>
#include <cstdio>
#include <string>

static bool same_file(const char *path,const std::string& expected) {
    struct stat actual{},wanted{};
    return path && !stat(path,&actual) && !stat(expected.c_str(),&wanted) &&
           actual.st_dev==wanted.st_dev && actual.st_ino==wanted.st_ino;
}

int main(int argc,char **argv) {
    if(argc>3)return 2;
    // Standalone package tests can run on a non-SteamOS Linux root.
    // Image qualification always checks the Valve layer on Intel.
    bool mesa_only=argc==2 && std::string(argv[1])=="--mesa-only";
    std::string lib=argc>=2&&!mesa_only?argv[1]:"/opt/command-os/graphics/lib";
    if(sizeof(void*)==4)lib+="32";
    const std::string vendor=argc==3?argv[2]:(sizeof(void*)==4?"/usr/lib32":"/usr/lib");
#ifndef __aarch64__
    const char *wsi=sizeof(void*)==4?"libVkLayer_FROG_gamescope_wsi_x86.so":
                                     "libVkLayer_FROG_gamescope_wsi_x86_64.so";
#endif
    struct Driver { const char *name,*symbol; bool direct; bool system=false; };
    const Driver drivers[]={
#ifdef __aarch64__
        {"libvulkan_broadcom.so","vk_icdGetInstanceProcAddr",false},
#else
        {"libvulkan_intel_hasvk.so","vk_icdGetInstanceProcAddr",false},
#endif
        {"libEGL_mesa.so.0","__egl_Main",false},
        {"libGLX_mesa.so.0","__glx_Main",false},
        {"libgbm.so.1","gbm_create_device",false},
        {"gbm/dri_gbm.so","gbmint_get_backend",true},
#ifdef __aarch64__
        {"dri/v3d_dri.so","__driDriverGetExtensions_v3d",true},
#else
        {"dri/crocus_dri.so","__driDriverGetExtensions_crocus",true},
        {wsi,"vkNegotiateLoaderLayerInterfaceVersion",true,true}
#endif
    };
    for(auto driver:drivers) {
        if(mesa_only && driver.system)continue;
        auto expected=(driver.system?vendor:lib)+"/"+driver.name;
        auto handle=dlopen(driver.direct?expected.c_str():driver.name,RTLD_NOW|RTLD_LOCAL);
        if(!handle) {
            std::fprintf(stderr,"%s: %s\n",driver.name,dlerror());
            return 1;
        }
        Dl_info selected{};
        auto symbol=dlsym(handle,driver.symbol);
        if(!symbol || !dladdr(symbol,&selected) || !same_file(selected.dli_fname,expected)) {
            std::fprintf(stderr,"expected %s in %s, found %s\n",driver.symbol,expected.c_str(),
                         selected.dli_fname?selected.dli_fname:"no matching symbol");
            return 1;
        }
        std::printf("%zu-bit %s in %s\n",8*sizeof(void*),driver.symbol,selected.dli_fname);
    }
}
