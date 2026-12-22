// SPDX-License-Identifier: MIT
// Compile with the CTS target's C++ flags, includes and standard library.
// This probe never creates an oversized Vulkan object or reserves large memory.
#include "tcuVector.hpp"
#include <vulkan/vulkan_core.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Vec = tcu::Vec4;
static_assert(sizeof(Vec) == 16 && sizeof(uint32_t) == 4);
constexpr uint32_t rays = 1u << 30;
constexpr uint64_t originBytes = uint64_t(rays) * sizeof(Vec);
constexpr uint64_t modeBytes = uint64_t(rays) * sizeof(uint32_t);

// The test multiplies in size_t before the cast to VkDeviceSize.
template <class Element> void host(const char *name, uint32_t count) {
    const auto bytes = static_cast<VkDeviceSize>(sizeof(Element) * count);
    std::vector<Element> items;
    std::cout << name << " size_expression=" << bytes << " vector_max=" << items.max_size();
    if (count > items.max_size()) {
        try {
            items.reserve(count);
        } catch (const std::length_error &) {
            std::cout << " reserve=length_error\n";
            return;
        }
        throw std::runtime_error("unexpected reserve success");
    }
    std::cout << " reserve=representable_untested\n";
}

template <class F> F entry(void *loader, const char *name) {
    auto ptr = reinterpret_cast<F>(dlsym(loader, name));
    if (!ptr)
        throw std::runtime_error(name);
    return ptr;
}

void caps() {
    auto loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!loader)
        throw std::runtime_error(dlerror());
    const auto create = entry<PFN_vkCreateInstance>(loader, "vkCreateInstance");
    const auto destroy = entry<PFN_vkDestroyInstance>(loader, "vkDestroyInstance");
    const auto devices = entry<PFN_vkEnumeratePhysicalDevices>(loader, "vkEnumeratePhysicalDevices");
    const auto props = entry<PFN_vkGetPhysicalDeviceProperties2>(loader, "vkGetPhysicalDeviceProperties2");
    const auto features = entry<PFN_vkGetPhysicalDeviceFeatures2>(loader, "vkGetPhysicalDeviceFeatures2");
    const auto memory = entry<PFN_vkGetPhysicalDeviceMemoryProperties>(loader, "vkGetPhysicalDeviceMemoryProperties");
    const auto extensions = entry<PFN_vkEnumerateDeviceExtensionProperties>(loader, "vkEnumerateDeviceExtensionProperties");
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;
    VkInstance instance{};
    if (create(&ci, nullptr, &instance) != VK_SUCCESS)
        throw std::runtime_error("vkCreateInstance");
    VkPhysicalDevice gpu{};
    uint32_t n = 1;
    if (devices(instance, &n, &gpu) != VK_SUCCESS || n != 1)
        throw std::runtime_error("expected one ICD device");
    VkPhysicalDeviceOpacityMicromapPropertiesEXT maps{};
    maps.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_PROPERTIES_EXT;
    VkPhysicalDeviceVulkan13Properties v13{};
    v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES;
    v13.pNext = &maps;
    VkPhysicalDeviceVulkan11Properties v11{};
    v11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES;
    v11.pNext = &v13;
    VkPhysicalDeviceProperties2 p{};
    p.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    p.pNext = &v11;
    props(gpu, &p);
    if (p.properties.deviceID != 0x0a2e || p.properties.vendorID != 0x8086)
        throw std::runtime_error("wrong GPU");
    const auto range = p.properties.limits.maxStorageBufferRange;
    std::cout << "GPU=" << p.properties.deviceName << " map4=" << maps.maxOpacity4StateSubdivisionLevel
              << " maxBufferSize=" << v13.maxBufferSize << " maxStorageBufferRange=" << range
              << " maxMemoryAllocationSize=" << v11.maxMemoryAllocationSize << '\n';
    if (extensions(gpu, nullptr, &n, nullptr) != VK_SUCCESS)
        throw std::runtime_error("extension count");
    std::vector<VkExtensionProperties> exts(n);
    if (extensions(gpu, nullptr, &n, exts.data()) != VK_SUCCESS)
        throw std::runtime_error("extension list");
    bool available = false;
    for (const auto &ext : exts)
        available |= !std::strcmp(ext.extensionName, VK_EXT_SHADER_64BIT_INDEXING_EXTENSION_NAME);
    VkPhysicalDeviceShader64BitIndexingFeaturesEXT index{};
    index.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_64_BIT_INDEXING_FEATURES_EXT;
    VkPhysicalDeviceFeatures2 f{};
    f.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    f.pNext = available ? &index : nullptr;
    features(gpu, &f);
    std::cout << "shaderInt64=" << f.features.shaderInt64 << " indexing_extension=" << available
              << " shader64BitIndexing=" << index.shader64BitIndexing << '\n';
    VkPhysicalDeviceMemoryProperties mem{};
    memory(gpu, &mem);
    for (uint32_t i = 0; i < mem.memoryHeapCount; ++i)
        std::cout << "heap=" << i << " bytes=" << mem.memoryHeaps[i].size << '\n';
    for (unsigned level = 12; level <= 15; ++level) {
        const uint64_t origins = uint64_t(sizeof(Vec)) << (2 * level);
        const uint64_t modes = uint64_t(sizeof(uint32_t)) << (2 * level);
        std::cout << "level=" << level << " origins=" << origins << " modes=" << modes
                  << " origin_fits_buffer=" << (origins <= v13.maxBufferSize)
                  << " origin_fits_range=" << (origins <= range)
                  << " origin_fits_allocation=" << (origins <= v11.maxMemoryAllocationSize) << '\n';
    }
    destroy(instance, nullptr);
    dlclose(loader);
}
} // namespace

int main(int argc, char **argv) try {
    std::cout << "bits=" << sizeof(size_t) * 8 << " rays=" << rays
              << " host_payload=" << originBytes + 2 * modeBytes
              << " buffer_payload=" << originBytes + modeBytes << '\n';
    host<Vec>("origins", rays);
    host<uint32_t>("modes", rays);
    if (argc == 1)
        caps();
    else if (argc != 2 || std::strcmp(argv[1], "--host-only"))
        return 2;
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
