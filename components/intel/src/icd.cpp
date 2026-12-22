#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <iostream>
#include <cstring>
int main(){
    uint32_t v=0;
    if(vkEnumerateInstanceVersion(&v)!=VK_SUCCESS||v!=VK_MAKE_API_VERSION(0,1,4,371))return 2;
    auto icd=dlopen("libvulkan_intel_hasvk.so",RTLD_NOW|RTLD_LOCAL);
    if(!icd){std::cerr<<dlerror()<<"\n";return 3;}
    auto resolver=reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(icd,"vk_icdGetInstanceProcAddr"));
    if(!resolver)return 4;
    auto enumerate=reinterpret_cast<PFN_vkEnumerateInstanceVersion>(resolver(nullptr,"vkEnumerateInstanceVersion"));
    uint32_t icdVersion=0;
    if(!enumerate||enumerate(&icdVersion)!=VK_SUCCESS)return 5;
    Dl_info info{};
    if(!dladdr(reinterpret_cast<void*>(resolver),&info)||!info.dli_fname||
       !std::strstr(info.dli_fname,"/opt/command-os/graphics/"))return 6;
    std::cout<<"PASS "<<sizeof(void*)*8<<"-bit Vulkan loader 1.4.371, HasVK instance "
        <<VK_VERSION_MAJOR(icdVersion)<<"."<<VK_VERSION_MINOR(icdVersion)<<"."<<VK_VERSION_PATCH(icdVersion)
        <<", device API untested\n";
    dlclose(icd);
}
