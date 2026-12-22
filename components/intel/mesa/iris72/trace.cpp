// Explicit, process-local Vulkan observation layer for host-side allocation failures.
// Observe only the API boundary. Never rewrite sizes, feature requests or results.
#include <vulkan/vk_layer.h>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace {
using Entry = PFN_vkVoidFunction;
struct Instance {
    PFN_vkGetInstanceProcAddr get;
    PFN_GetPhysicalDeviceProcAddr physical;
    PFN_vkDestroyInstance destroy;
};
struct Device {
    PFN_vkGetDeviceProcAddr get;
    PFN_vkDestroyDevice destroy;
    PFN_vkCreateBuffer buffer;
    PFN_vkCmdDispatch dispatch;
    PFN_vkQueueSubmit submit;
    PFN_vkUpdateDescriptorSets update;
};

// Child handles share the dispatch table of their parent. Never hold the map
// lock across a call to a lower layer.
template<class Table> struct Registry {
    std::mutex mutex;
    std::unordered_map<void *, Table> data;
    static void *key(const void *object) {
        void *table;
        std::memcpy(&table, object, sizeof(table));
        return table;
    }
    void add(const void *object, Table entry) {
        std::lock_guard guard(mutex);
        data[key(object)] = entry;
    }
    Table get(const void *object, bool remove = false) {
        std::lock_guard guard(mutex);
        auto it = data.find(key(object));
        if (it == data.end()) return {};
        auto entry = it->second;
        if (remove) data.erase(it);
        return entry;
    }
};
Registry<Instance> instances;
Registry<Device> devices;

template<class Info> Info *link(const void *head, VkStructureType type) {
    for (auto *p = static_cast<const VkBaseInStructure *>(head); p; p = p->pNext) {
        if (p->sType != type) continue;
        auto *info = reinterpret_cast<Info *>(const_cast<VkBaseInStructure *>(p));
        if (info->function == VK_LAYER_LINK_INFO) return info;
    }
    return nullptr;
}

VKAPI_ATTR VkResult VKAPI_CALL createInstance(const VkInstanceCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkInstance *out) {
    auto *chain = link<VkLayerInstanceCreateInfo>(info->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO);
    if (!chain || !chain->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;
    auto *layer = chain->u.pLayerInfo;
    auto get = layer->pfnNextGetInstanceProcAddr;
    auto physical = layer->pfnNextGetPhysicalDeviceProcAddr;
    auto next = reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance"));
    if (!next) return VK_ERROR_INITIALIZATION_FAILED;
    chain->u.pLayerInfo = layer->pNext;
    auto rc = next(info, allocator, out);
    if (rc == VK_SUCCESS) {
        auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(get(*out, "vkDestroyInstance"));
        instances.add(*out, {get, physical, destroy});
        std::fprintf(stderr, "iris72 instance abi=%zu\n", sizeof(void *) * 8);
    }
    return rc;
}
VKAPI_ATTR void VKAPI_CALL destroyInstance(VkInstance i, const VkAllocationCallbacks *allocator) {
    if (i) instances.get(i, true).destroy(i, allocator);
}
VKAPI_ATTR VkResult VKAPI_CALL createDevice(VkPhysicalDevice gpu, const VkDeviceCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkDevice *out) {
    auto *chain = link<VkLayerDeviceCreateInfo>(info->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO);
    if (!chain || !chain->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;
    auto *layer = chain->u.pLayerInfo;
    auto get = layer->pfnNextGetDeviceProcAddr;
    auto next = reinterpret_cast<PFN_vkCreateDevice>(layer->pfnNextGetInstanceProcAddr(nullptr, "vkCreateDevice"));
    if (!next) return VK_ERROR_INITIALIZATION_FAILED;
    chain->u.pLayerInfo = layer->pNext;
    auto rc = next(gpu, info, allocator, out);
    if (rc == VK_SUCCESS) {
        devices.add(*out, {get,
            reinterpret_cast<PFN_vkDestroyDevice>(get(*out, "vkDestroyDevice")),
            reinterpret_cast<PFN_vkCreateBuffer>(get(*out, "vkCreateBuffer")),
            reinterpret_cast<PFN_vkCmdDispatch>(get(*out, "vkCmdDispatch")),
            reinterpret_cast<PFN_vkQueueSubmit>(get(*out, "vkQueueSubmit")),
            reinterpret_cast<PFN_vkUpdateDescriptorSets>(get(*out, "vkUpdateDescriptorSets"))});
    }
    return rc;
}
VKAPI_ATTR void VKAPI_CALL destroyDevice(VkDevice d, const VkAllocationCallbacks *allocator) {
    if (d) devices.get(d, true).destroy(d, allocator);
}
VKAPI_ATTR VkResult VKAPI_CALL buffer(VkDevice d, const VkBufferCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkBuffer *out) {
    auto rc = devices.get(d).buffer(d, info, allocator, out);
    if (info->size >= (64u << 20) || rc != VK_SUCCESS)
        std::fprintf(stderr, "iris72 buffer bytes=%" PRIu64 " usage=%u rc=%d\n",
                     info->size, info->usage, int(rc));
    return rc;
}
VKAPI_ATTR void VKAPI_CALL update(VkDevice d, uint32_t n, const VkWriteDescriptorSet *writes,
    uint32_t copies, const VkCopyDescriptorSet *copy) {
    devices.get(d).update(d, n, writes, copies, copy);
    for (uint32_t i = 0; i < n; ++i) {
        const auto &w = writes[i];
        if (w.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER && w.descriptorCount == 1 && w.pBufferInfo)
            std::fprintf(stderr, "iris72 storage binding=%u offset=%" PRIu64 " whole=%d\n",
                w.dstBinding, w.pBufferInfo->offset, int(w.pBufferInfo->range == VK_WHOLE_SIZE));
    }
}
VKAPI_ATTR void VKAPI_CALL dispatch(VkCommandBuffer cb, uint32_t x, uint32_t y, uint32_t z) {
    devices.get(cb).dispatch(cb, x, y, z);
    std::fprintf(stderr, "iris72 dispatch groups=%u,%u,%u\n", x, y, z);
}
VKAPI_ATTR VkResult VKAPI_CALL submit(VkQueue q, uint32_t count, const VkSubmitInfo *info, VkFence fence) {
    auto rc = devices.get(q).submit(q, count, info, fence);
    std::fprintf(stderr, "iris72 submit count=%u rc=%d\n", count, int(rc));
    return rc;
}
VKAPI_ATTR Entry VKAPI_CALL getDevice(VkDevice d, const char *name);
Entry knownDevice(const char *name) {
    if (!std::strcmp(name, "vkGetDeviceProcAddr")) return Entry(getDevice);
    if (!std::strcmp(name, "vkDestroyDevice")) return Entry(destroyDevice);
    if (!std::strcmp(name, "vkCreateBuffer")) return Entry(buffer);
    if (!std::strcmp(name, "vkUpdateDescriptorSets")) return Entry(update);
    if (!std::strcmp(name, "vkCmdDispatch")) return Entry(dispatch);
    if (!std::strcmp(name, "vkQueueSubmit")) return Entry(submit);
    return nullptr;
}
VKAPI_ATTR Entry VKAPI_CALL getDevice(VkDevice d, const char *name) {
    if (auto f = knownDevice(name)) return f;
    if (d) if (auto next = devices.get(d).get) return next(d, name);
    return nullptr;
}
VKAPI_ATTR Entry VKAPI_CALL getInstance(VkInstance i, const char *name) {
    if (!std::strcmp(name, "vkGetInstanceProcAddr")) return Entry(getInstance);
    if (!std::strcmp(name, "vkCreateInstance")) return Entry(createInstance);
    if (!i) return nullptr;
    if (!std::strcmp(name, "vkDestroyInstance")) return Entry(destroyInstance);
    if (!std::strcmp(name, "vkCreateDevice")) return Entry(createDevice);
    if (auto f = knownDevice(name)) return f;
    if (auto next = instances.get(i).get) return next(i, name);
    return nullptr;
}
VKAPI_ATTR Entry VKAPI_CALL getPhysical(VkInstance i, const char *name) {
    if (i) if (auto next = instances.get(i).physical) return next(i, name);
    return nullptr;
}
} // namespace

extern "C" __attribute__((visibility("default"))) VKAPI_ATTR VkResult VKAPI_CALL
vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *iface) {
    if (!iface || iface->loaderLayerInterfaceVersion < 2) return VK_ERROR_INITIALIZATION_FAILED;
    iface->loaderLayerInterfaceVersion = 2;
    iface->pfnGetInstanceProcAddr = getInstance;
    iface->pfnGetDeviceProcAddr = getDevice;
    iface->pfnGetPhysicalDeviceProcAddr = getPhysical;
    return VK_SUCCESS;
}
