// SPDX-License-Identifier: MIT
// Direct, externally pinned V3DV ICD. Only query properties. No import or submission.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr, "HOST_GATE_REFUSED line=%d check=%s\n", __LINE__, #x); return 2; } } while (0)
#define PROC(name) auto name = reinterpret_cast<PFN_##name>(get(ctx.instance, #name)); REQUIRE(name)
template<class T> static T info(VkStructureType s) { T t{}; t.sType=s; return t; }
struct Context {
    VkInstance instance{};
    VkDevice device{};
    PFN_vkDestroyInstance endInstance{};
    PFN_vkDestroyDevice endDevice{};
    ~Context() {
        if (device && endDevice) endDevice(device, nullptr);
        if (instance && endInstance) endInstance(instance, nullptr);
    }
};

int main(int argc, char **argv) {
    REQUIRE(argc == 3 && argv[1][0] == '/');
    const bool want = !std::strcmp(argv[2], "exposed");
    const bool shim = !std::strcmp(argv[2], "shim-hidden");
    REQUIRE(want || shim || !std::strcmp(argv[2], "hidden"));
    for (const char *key : {"VKT_GPU","VK_INSTANCE_LAYERS","V3DV_VIDEO","LD_AUDIT",
                            "MESA_VK_VERSION_OVERRIDE","MESA_EXTENSION_OVERRIDE"})
        REQUIRE(!std::getenv(key));
    const char *pre = std::getenv("LD_PRELOAD");
    if (shim) {
        // Bypass the shim's simulated device directory for this absence check.
        struct stat st{};
        auto absent = [&](const char *path) {
            return syscall(SYS_newfstatat, AT_FDCWD, path, &st, AT_SYMLINK_NOFOLLOW)==-1 && errno==ENOENT;
        };
        REQUIRE(absent("/dev/dri"));
        for (unsigned i=0;i<64;++i) {
            char path[32];
            std::snprintf(path,sizeof(path),"/dev/video%u",i);
            REQUIRE(absent(path));
        }
        REQUIRE(pre && *pre == '/' && !std::strpbrk(pre, ": \n\t") &&
                !std::strcmp(std::strrchr(pre, '/')+1,"libv3d_noop_drm_shim.so") &&
                dlopen(pre, RTLD_NOW|RTLD_NOLOAD));
    } else REQUIRE(!pre);

    auto icd = dlopen(argv[1], RTLD_NOW|RTLD_LOCAL);
    REQUIRE(icd);
    auto sym = dlsym(icd, "vk_icdGetInstanceProcAddr");
    Dl_info origin{};
    struct stat a{}, b{};
    REQUIRE(sym && dladdr(sym,&origin) && origin.dli_fname &&
            !stat(argv[1],&a) && !stat(origin.dli_fname,&b) &&
            a.st_dev == b.st_dev && a.st_ino == b.st_ino);
    auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(sym);
    auto negotiate = reinterpret_cast<VkResult(*)(uint32_t*)>(
        dlsym(icd,"vk_icdNegotiateLoaderICDInterfaceVersion"));
    uint32_t abi = 5;
    REQUIRE(negotiate && negotiate(&abi)==VK_SUCCESS && abi==5);
    Context ctx;
    PROC(vkCreateInstance);
    auto app = info<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.apiVersion = VK_API_VERSION_1_3;
    app.pApplicationName = "command-host-query";
    auto ci = info<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    ci.pApplicationInfo = &app;
    REQUIRE(vkCreateInstance(&ci,nullptr,&ctx.instance)==VK_SUCCESS && ctx.instance);
    PROC(vkDestroyInstance);
    ctx.endInstance = vkDestroyInstance;
    PROC(vkEnumeratePhysicalDevices);
    PROC(vkEnumerateDeviceExtensionProperties);
    PROC(vkGetPhysicalDeviceExternalBufferProperties);
    PROC(vkGetPhysicalDeviceProperties2);
    PROC(vkGetPhysicalDeviceMemoryProperties);
    uint32_t n = 1;
    VkPhysicalDevice pd{};
    REQUIRE(vkEnumeratePhysicalDevices(ctx.instance,&n,&pd)==VK_SUCCESS && n==1 && pd);
    n = 0;
    REQUIRE(vkEnumerateDeviceExtensionProperties(pd,nullptr,&n,nullptr)==VK_SUCCESS && n && n<1024);
    std::vector<VkExtensionProperties> list(n);
    REQUIRE(vkEnumerateDeviceExtensionProperties(pd,nullptr,&n,list.data())==VK_SUCCESS && n==list.size());
    const char *ext = VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME;
    bool exposed = false;
    for (auto &e : list) if (!std::strcmp(e.extensionName,ext)) {
        REQUIRE(!exposed && e.specVersion==VK_EXT_EXTERNAL_MEMORY_HOST_SPEC_VERSION);
        exposed = true;
    }

    auto driver = info<VkPhysicalDeviceDriverProperties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES);
    auto host = info<VkPhysicalDeviceExternalMemoryHostPropertiesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT);
    auto p = info<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
    p.pNext = &driver;
    if (exposed) driver.pNext = &host;
    vkGetPhysicalDeviceProperties2(pd,&p);
    REQUIRE(driver.driverID==VK_DRIVER_ID_MESA_V3DV && p.properties.vendorID==0x14e4 &&
            !std::strcmp(p.properties.deviceName,"V3D 7.1.10.2") && p.properties.apiVersion>=VK_API_VERSION_1_3);
    VkPhysicalDeviceMemoryProperties m{};
    vkGetPhysicalDeviceMemoryProperties(pd,&m);
    REQUIRE(m.memoryTypeCount && m.memoryTypeCount<=VK_MAX_MEMORY_TYPES);
    const auto flags = m.memoryTypeCount>2 ? m.memoryTypes[2].propertyFlags : 0u;
    auto q = info<VkPhysicalDeviceExternalBufferInfo>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO);
    q.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    q.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
    auto out = info<VkExternalBufferProperties>(VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES);
    vkGetPhysicalDeviceExternalBufferProperties(pd,&q,&out);
    const auto &e = out.externalMemoryProperties;
    auto indirect = q;
    indirect.usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    auto negative = info<VkExternalBufferProperties>(VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES);
    vkGetPhysicalDeviceExternalBufferProperties(pd,&indirect,&negative);
    const auto &neg = negative.externalMemoryProperties;
    std::printf("HOST_INDIRECT features=%x compatible=%x export=%x\n",
        neg.externalMemoryFeatures,neg.compatibleHandleTypes,neg.exportFromImportedHandleTypes);
    const long page = sysconf(_SC_PAGESIZE);
    const auto alignment = host.minImportedHostPointerAlignment;
    std::printf("HOST_GATE driver=%s mode=%s ext=%d features=%x compatible=%x export=%x types=%u type2_flags=%x page=%ld alignment=%llu\n",
        driver.driverName, argv[2], int(exposed), e.externalMemoryFeatures, e.compatibleHandleTypes,
        e.exportFromImportedHandleTypes, m.memoryTypeCount, flags, page, (unsigned long long)alignment);
    REQUIRE(exposed==want && e.compatibleHandleTypes==q.handleType && !e.exportFromImportedHandleTypes);
    const bool indirect_ok = neg.compatibleHandleTypes==q.handleType &&
                             !neg.externalMemoryFeatures && !neg.exportFromImportedHandleTypes;
    if (!exposed) {
        REQUIRE(!e.externalMemoryFeatures && indirect_ok);
        std::puts("HOST_GATE_PASS exposed=0 pointer_query=0 imported=0 submitted=0");
        return 0;
    }
    REQUIRE(e.externalMemoryFeatures==VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT);
    REQUIRE(flags==(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT));
    REQUIRE(page>0 && page<=1048576 && !(page&(page-1)) && alignment==VkDeviceSize(page));

    PROC(vkCreateDevice);
    PROC(vkDestroyDevice);
    PROC(vkGetDeviceProcAddr);
    ctx.endDevice = vkDestroyDevice;
    const float priority = 0.5f;
    auto queue = info<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    auto dc = info<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    dc.queueCreateInfoCount = 1;
    dc.pQueueCreateInfos = &queue;
    dc.enabledExtensionCount = 1;
    dc.ppEnabledExtensionNames = &ext;
    REQUIRE(vkCreateDevice(pd,&dc,nullptr,&ctx.device)==VK_SUCCESS && ctx.device);
    auto pointer = reinterpret_cast<PFN_vkGetMemoryHostPointerPropertiesEXT>(
        vkGetDeviceProcAddr(ctx.device,"vkGetMemoryHostPointerPropertiesEXT"));
    auto buffer = reinterpret_cast<PFN_vkGetDeviceBufferMemoryRequirements>(
        vkGetDeviceProcAddr(ctx.device,"vkGetDeviceBufferMemoryRequirements"));
    REQUIRE(pointer && buffer);
    auto external = info<VkExternalMemoryBufferCreateInfo>(VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO);
    external.handleTypes = q.handleType;
    auto shape = info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    shape.pNext = &external;
    shape.usage = q.usage;
    shape.size = 65536;
    auto req = info<VkDeviceBufferMemoryRequirements>(VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS);
    req.pCreateInfo = &shape;
    auto reply = info<VkMemoryRequirements2>(VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2);
    buffer(ctx.device,&req,&reply);
    const auto &r = reply.memoryRequirements;
    REQUIRE(r.size>=shape.size && r.size<=1048576 && r.alignment && !(r.alignment&(r.alignment-1)));
    const VkDeviceSize bytes = (r.size+alignment-1)&~(alignment-1);
    REQUIRE(bytes>=r.size && bytes-r.size<alignment && !(bytes%alignment));
    void *memory = nullptr;
    REQUIRE(posix_memalign(&memory,alignment,bytes)==0 && memory);
    auto hp = info<VkMemoryHostPointerPropertiesEXT>(VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT);
    const auto result = pointer(ctx.device,q.handleType,memory,&hp);
    std::free(memory);
    REQUIRE(result==VK_SUCCESS);
    std::printf("HOST_MASK pointer=%x buffer=%x common=%x requested=65536 required=%llu rounded=%llu\n",
        hp.memoryTypeBits,r.memoryTypeBits,hp.memoryTypeBits&r.memoryTypeBits,
        (unsigned long long)r.size,(unsigned long long)bytes);
    REQUIRE(hp.memoryTypeBits==(1u<<2) && (r.memoryTypeBits&(1u<<2)));
    REQUIRE(indirect_ok);
    std::puts("HOST_GATE_PASS exposed=1 pointer_query=1 imported=0 submitted=0");
}
