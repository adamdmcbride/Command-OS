// SPDX-License-Identifier: MIT
#include <algorithm>
// Ordinary loader discovery only. No logical device, queues or GPU commands.
#include <vulkan/vulkan_core.h>

#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {
struct Instance {
    VkInstance handle{};
    ~Instance() {
        if (handle)
            vkDestroyInstance(handle, nullptr);
    }
};

bool api14(uint32_t version) {
    return VK_API_VERSION_VARIANT(version) == 0 && version >= VK_API_VERSION_1_4;
}

void version(const char *name, uint32_t v) {
    std::fprintf(stderr, " %s=%u.%u.%u", name, VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v),
                 VK_API_VERSION_PATCH(v));
}

void uuid(const char *name, const uint8_t *bytes) {
    std::fprintf(stderr, " %s=", name);
    for (unsigned i = 0; i < VK_UUID_SIZE; ++i)
        std::fprintf(stderr, "%02x", unsigned(bytes[i]));
}

template <class Enumerate>
bool extensions(const char *scope, Enumerate enumerate, std::set<std::string> &names) {
    uint32_t n = 0;
    if (enumerate(&n, nullptr) != VK_SUCCESS || n == 0 || n > 65536)
        return false;
    std::vector<VkExtensionProperties> list(n);
    if (enumerate(&n, list.data()) != VK_SUCCESS || n != list.size())
        return false;
    for (const auto &ext : list) {
        const auto *name = ext.extensionName;
        if (!std::memchr(name, 0, sizeof ext.extensionName) || std::strncmp(name, "VK_", 3) ||
            std::strpbrk(name, "\t\r\n "))
            return false;
        names.emplace(name);
    }
    std::fprintf(stderr, "vulkan %s_extensions=%u\n", scope, n);
    return true;
}

int refuse(const char *step) {
    std::fprintf(stderr, "vulkan discovery refused at %s\n", step);
    return 1;
}
} // namespace

int main() {
    uint32_t loader{};
    if (vkEnumerateInstanceVersion(&loader) != VK_SUCCESS || !api14(loader))
        return refuse("loader version");
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "Command Vulkan inventory";
    app.apiVersion = VK_API_VERSION_1_4;
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &app;
    VkInstance handle{};
    if (vkCreateInstance(&info, nullptr, &handle) != VK_SUCCESS || !handle)
        return refuse("instance");
    const Instance instance{handle};
    VkPhysicalDevice gpu{};
    uint32_t count = 1;
    if (vkEnumeratePhysicalDevices(instance.handle, &count, &gpu) != VK_SUCCESS || count != 1 ||
        !gpu)
        return refuse("single physical device");

    VkPhysicalDeviceProperties2 props{};
    props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    VkPhysicalDeviceVulkan11Properties ids{};
    ids.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES;
    VkPhysicalDeviceVulkan12Properties driver{};
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES;
    props.pNext = &ids;
    ids.pNext = &driver;
    vkGetPhysicalDeviceProperties2(gpu, &props);
    const auto &p = props.properties;
    if (!api14(p.apiVersion) || p.vendorID != 0x14e4 || driver.driverID != VK_DRIVER_ID_MESA_V3DV ||
        std::strncmp(p.deviceName, "V3D ", 4))
        return refuse("V3DV identity or version");
    std::fprintf(stderr, "vulkan device=%s driver=%s info=%s driver_version=%u", p.deviceName,
                 driver.driverName, driver.driverInfo, p.driverVersion);
    version("api", p.apiVersion);
    version("loader", loader);
    uuid("device_uuid", ids.deviceUUID);
    uuid("driver_uuid", ids.driverUUID);
    uuid("pipeline_cache_uuid", p.pipelineCacheUUID);
    std::fputc('\n', stderr);

    std::set<std::string> names;
    if (!extensions(
            "instance",
            [](uint32_t *n, VkExtensionProperties *v) {
                return vkEnumerateInstanceExtensionProperties(nullptr, n, v);
            },
            names) ||
        !extensions(
            "device",
            [gpu](uint32_t *n, VkExtensionProperties *v) {
                return vkEnumerateDeviceExtensionProperties(gpu, nullptr, n, v);
            },
            names))
        return refuse("extension lists");

    VkPhysicalDeviceFeatures2 features{};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    const auto &v10 = features.features;
    VkPhysicalDeviceVulkan11Features v11{};
    VkPhysicalDeviceVulkan12Features v12{};
    VkPhysicalDeviceVulkan13Features v13{};
    VkPhysicalDeviceVulkan14Features v14{};
    v11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    v14.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES;
    features.pNext = &v11;
    v11.pNext = &v12;
    v12.pNext = &v13;
    v13.pNext = &v14;
    vkGetPhysicalDeviceFeatures2(gpu, &features);
    std::string rows;
    for (const auto &name : names)
        rows += "vulkan\textension\t" + name + "\t1\n";
#define FIELD(group, name)                                                                         \
    do {                                                                                           \
        const VkBool32 value = group.name;                                                         \
        if (value != VK_TRUE && value != VK_FALSE)                                                 \
            return refuse(#group "." #name);                                                       \
        rows += "vulkan\tbit\t" #group "." #name "\t";                                             \
        rows += value ? "1\n" : "0\n";                                                             \
    } while (false);
#include "features.inc"
#undef FIELD
    rows += "vulkan\tend\tvulkan\t" +
            std::to_string(std::count(rows.begin(), rows.end(), (char)10)) + "\n";
    if (std::fwrite(rows.data(), 1, rows.size(), stdout) != rows.size() || std::fflush(stdout) != 0)
        return refuse("output");
    return 0;
}
