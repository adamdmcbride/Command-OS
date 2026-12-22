// Run inside the same container and loader environment as the game. No device
// creation, implicit GPU selection or driver overrides. Multiple devices are ambiguous.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <link.h>
#include <string_view>
#include <iostream>
#include <vector>
#include <stdexcept>
#include <cstdio>
#include <fstream>
#include <sys/stat.h>
#include <sys/sysmacros.h>
using namespace std;

// Check the backing inode of the mapped program headers. A pathname alone
// can refer to a replacement file by the time the probe reads it.
static bool mapped_driver(const char *path, uintptr_t headers) {
    struct stat st{};
    if (!headers || stat(path, &st) || !S_ISREG(st.st_mode)) return false;
    ifstream maps("/proc/self/maps");
    string line;
    while (getline(maps, line)) {
        unsigned long long lo, hi, inode;
        unsigned int maj, min;
        if (sscanf(line.c_str(), "%llx-%llx %*s %*s %x:%x %llu", &lo, &hi, &maj, &min, &inode)==5
            && lo <= headers && headers < hi)
            return st.st_dev==makedev(maj,min) && st.st_ino==inode;
    }
    return false;
}

int main(int argc, char **argv) try {
    const char *expected = nullptr;
    if (argc==3 && string_view(argv[1])=="--expect-driver" && argv[2][0]=='/') expected=argv[2];
    else if (argc!=1) throw runtime_error("usage: command-vulkan-check [--expect-driver /path/to/driver]");
    void *library = dlopen("libvulkan.so.1", RTLD_NOW|RTLD_LOCAL);
    if (!library) throw runtime_error("loader unavailable");
    auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library,"vkGetInstanceProcAddr"));
    if (!get) throw runtime_error("missing loader entry");
    auto create = reinterpret_cast<PFN_vkCreateInstance>(get(nullptr,"vkCreateInstance"));
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "command-vulkan-check";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &app;
    VkInstance instance{};
    if (!create || create(&info,nullptr,&instance) != VK_SUCCESS) throw runtime_error("instance unavailable");
    auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(get(instance,"vkDestroyInstance"));
    auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(get(instance,"vkEnumeratePhysicalDevices"));
    auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(get(instance,"vkGetPhysicalDeviceProperties"));
    auto features = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(get(instance,"vkGetPhysicalDeviceFeatures2"));
    if (!destroy || !enumerate || !properties || !features) throw runtime_error("missing query entry");
    uint32_t count{};
    if (enumerate(instance,&count,nullptr) != VK_SUCCESS || !count || count>64)
        throw runtime_error("no reliable device inventory");
    vector<VkPhysicalDevice> devices(count);
    if (enumerate(instance,&count,devices.data()) != VK_SUCCESS || count != devices.size())
        throw runtime_error("device inventory changed");
    bool known = count == 1, meets = false;
    for (auto gpu : devices) {
        VkPhysicalDeviceProperties p{};
        properties(gpu,&p);
        VkPhysicalDeviceVulkan12Features v{};
        v.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        VkPhysicalDeviceFeatures2 f{};
        f.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        f.pNext = &v;
        const bool modern = VK_API_VERSION_VARIANT(p.apiVersion)==0 && p.apiVersion >= VK_API_VERSION_1_2;
        if (modern) features(gpu,&f);
        if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU || VK_API_VERSION_VARIANT(p.apiVersion)!=0
            || VK_API_VERSION_MAJOR(p.apiVersion)!=1)
            known = false;
        if (expected) {
            const string_view path(expected);
            const bool intel = path.ends_with("/libvulkan_intel_hasvk.so") && p.vendorID==0x8086;
            const bool pi = path.ends_with("/libvulkan_broadcom.so") && p.vendorID==0x14e4;
            known &= (intel || pi) && p.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
        }
        meets = modern && p.apiVersion >= VK_API_VERSION_1_3 && v.descriptorIndexing && v.storageBuffer8BitAccess;
        cout << "abi=" << 8*sizeof(void*) << " gpu=" << p.deviceName << " vendor=" << p.vendorID
             << " device=" << p.deviceID << " driver=" << p.driverVersion
             << " vulkan=" << VK_API_VERSION_MAJOR(p.apiVersion) << '.' << VK_API_VERSION_MINOR(p.apiVersion)
             << " descriptorIndexing=" << (modern ? int(v.descriptorIndexing) : -1)
             << " storageBuffer8BitAccess=" << (modern ? int(v.storageBuffer8BitAccess) : -1) << '\n';
    }
    struct Drivers { unsigned count{}; uintptr_t headers{}; } drivers;
    dl_iterate_phdr([](dl_phdr_info *item, size_t, void *data) {
        string_view file(item->dlpi_name);
        auto name = file.substr(file.find_last_of('/') + 1);
        if (name.starts_with("libvulkan_") || name.starts_with("libvulkan.so"))
            cout << "mapped=" << file << '\n';
        if (name.starts_with("libvulkan_")) {
            auto &found = *static_cast<Drivers *>(data);
            ++found.count;
            found.headers = reinterpret_cast<uintptr_t>(item->dlpi_phdr);
        }
        return 0;
    }, &drivers);
    if (expected) known &= drivers.count==1 && mapped_driver(expected, drivers.headers);
    destroy(instance,nullptr);
    dlclose(library);
    cout << "dxvk_screen=" << (!known ? "unknown" : meets ? "meets-three-checks" : "missing-feature") << '\n';
    // Reserve a distinct result for a verified shortfall. A generic failure
    // (including exit 1 from another executable) cannot request Sarek.
    return known ? (meets ? 0 : expected ? 10 : 1) : 2;
} catch (const exception &e) {
    cerr << "dxvk_screen=unknown reason=" << e.what() << '\n';
    return 2;
}
