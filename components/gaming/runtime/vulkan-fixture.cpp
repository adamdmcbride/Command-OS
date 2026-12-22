// Synthetic Vulkan loader for the isolated CTest directory only. Load a
// separate copy as a stand-in ICD to exercise the real inode comparison.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <cstdlib>
#include <dlfcn.h>
#include <string_view>

using namespace std;
static bool scenario(string_view value) {
    auto mode=getenv("TEST_GPU");
    return mode && mode==value;
}
static VkResult create(const VkInstanceCreateInfo *,const VkAllocationCallbacks *,VkInstance *out) {
    const char *icd=getenv("TEST_LIBRARY");
    if (!icd || !dlopen(icd,RTLD_NOW) || scenario("broken")) return VK_ERROR_INITIALIZATION_FAILED;
    *out=reinterpret_cast<VkInstance>(1);
    return VK_SUCCESS;
}
static void destroy_instance(VkInstance,const VkAllocationCallbacks *) {}
static VkResult enumerate(VkInstance,uint32_t *n,VkPhysicalDevice *devices) {
    *n=scenario("multiple") ? 2 : 1;
    if (devices) for (uint32_t i=0;i<*n;i++) devices[i]=reinterpret_cast<VkPhysicalDevice>(i+1);
    return VK_SUCCESS;
}
static void properties(VkPhysicalDevice,VkPhysicalDeviceProperties *p) {
    p->deviceType=scenario("cpu") ? VK_PHYSICAL_DEVICE_TYPE_CPU : VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    p->apiVersion=scenario("old") ? VK_API_VERSION_1_2 : VK_API_VERSION_1_3;
    const bool pi=string_view(getenv("TEST_LIBRARY")).ends_with("libvulkan_broadcom.so");
    p->vendorID=scenario("wrong-vendor") ? 0 : pi ? 0x14e4 : 0x8086;
}
static void features(VkPhysicalDevice,VkPhysicalDeviceFeatures2 *p) {
    auto v=static_cast<VkPhysicalDeviceVulkan12Features *>(p->pNext);
    v->descriptorIndexing=!scenario("no-index");
    v->storageBuffer8BitAccess=!scenario("no-storage");
}
extern "C" VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance,const char *name) {
    string_view key(name);
    if (key=="vkCreateInstance") return reinterpret_cast<PFN_vkVoidFunction>(create);
    if (key=="vkDestroyInstance") return reinterpret_cast<PFN_vkVoidFunction>(destroy_instance);
    if (key=="vkEnumeratePhysicalDevices") return reinterpret_cast<PFN_vkVoidFunction>(enumerate);
    if (key=="vkGetPhysicalDeviceProperties") return reinterpret_cast<PFN_vkVoidFunction>(properties);
    if (key=="vkGetPhysicalDeviceFeatures2") return reinterpret_cast<PFN_vkVoidFunction>(features);
    return nullptr;
}
