// SPDX-License-Identifier: MIT
// Verify the V3DV priority path used during Monado startup. No submissions.
// Exercise VK_KHR_global_priority with Vulkan 1.3 and core with Vulkan 1.4.
#include <vulkan/vulkan.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

static void require(bool good, const char *reason) {
    if (!good) throw std::runtime_error(reason);
}
static void check(VkResult r, const char *reason) {
    if (r != VK_SUCCESS) {
        std::fprintf(stderr, "%s result=%d\n", reason, int(r));
        throw std::runtime_error(reason);
    }
}

struct Instance {
    VkInstance handle{};
    ~Instance() { if (handle) vkDestroyInstance(handle, nullptr); }
};

using Priority = VkQueueGlobalPriority;
static constexpr std::array levels{VK_QUEUE_GLOBAL_PRIORITY_LOW, VK_QUEUE_GLOBAL_PRIORITY_MEDIUM,
                                   VK_QUEUE_GLOBAL_PRIORITY_HIGH, VK_QUEUE_GLOBAL_PRIORITY_REALTIME};

static void probe(bool extension) {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = extension ? VK_API_VERSION_1_3 : VK_API_VERSION_1_4;
    VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ii.pApplicationInfo = &app;
    Instance instance;
    check(vkCreateInstance(&ii, nullptr, &instance.handle), "instance");
    uint32_t count=1;
    VkPhysicalDevice pd{};
    check(vkEnumeratePhysicalDevices(instance.handle, &count, &pd), "enumerate devices");
    require(count==1 && pd, "single device required");
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(pd, &props);
    require(props.vendorID==0x14e4 && !std::strcmp(props.deviceName, "V3D 7.1.10.2") &&
            props.apiVersion>=VK_API_VERSION_1_4, "expected Pi V3DV 1.4");
    std::printf("device=%s extension=%d id=0x%X version=%u cache=",props.deviceName,
                int(extension), props.deviceID, props.driverVersion);
    for (auto byte : props.pipelineCacheUUID) std::printf("%02x",unsigned(byte));
    std::puts("");
    const char *name=VK_KHR_GLOBAL_PRIORITY_EXTENSION_NAME;
    if (extension) {
        check(vkEnumerateDeviceExtensionProperties(pd,nullptr,&count,nullptr),"count extensions");
        std::vector<VkExtensionProperties> exts(count);
        check(vkEnumerateDeviceExtensionProperties(pd,nullptr,&count,exts.data()),"list extensions");
        require(std::any_of(exts.begin(),exts.end(),[&](auto &e){return !std::strcmp(name,e.extensionName);}),
                "missing KHR_global_priority");
    }
    vkGetPhysicalDeviceQueueFamilyProperties2(pd,&count,nullptr);
    require(count>0,"missing queues");
    std::vector<VkQueueFamilyGlobalPriorityProperties> queries(count,
        {VK_STRUCTURE_TYPE_QUEUE_FAMILY_GLOBAL_PRIORITY_PROPERTIES});
    std::vector<VkQueueFamilyProperties2> families(count);
    for (uint32_t i=0;i<count;++i)
        families[i]={VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2,&queries[i]};
    vkGetPhysicalDeviceQueueFamilyProperties2(pd,&count,families.data());
    uint32_t found=0;
    for (uint32_t family=0;family<count;++family) {
        const auto &q=families[family].queueFamilyProperties;
        if (!q.queueCount || !(q.queueFlags & VK_QUEUE_COMPUTE_BIT)) continue;
        ++found;
        const auto &info=queries[family];
        require(info.priorityCount>0 && info.priorityCount<=levels.size(),"invalid priority count");
        auto begin=info.priorities, end=begin+info.priorityCount;
        require(std::adjacent_find(begin,end,[](auto x,auto y){return x>=y;})==end, "unordered priorities");
        for (auto p=begin;p!=end;++p)
            require(std::find(levels.begin(),levels.end(),*p)!=levels.end(),"unknown priority");
        require(std::find(begin,end,VK_QUEUE_GLOBAL_PRIORITY_MEDIUM)!=end,"missing MEDIUM");
        auto create=[&](Priority level, bool use_default=false) {
            float priority=1.0f;
            VkDeviceQueueGlobalPriorityCreateInfo gp{VK_STRUCTURE_TYPE_DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO};
            gp.globalPriority=level;
            VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
            qi.pNext=use_default?nullptr:&gp;
            qi.queueFamilyIndex=family;
            qi.queueCount=1;
            qi.pQueuePriorities=&priority;
            VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
            di.queueCreateInfoCount=1;
            di.pQueueCreateInfos=&qi;
            if (extension) {di.enabledExtensionCount=1;di.ppEnabledExtensionNames=&name;}
            VkDevice device{};
            const VkResult rc=vkCreateDevice(pd,&di,nullptr,&device);
            const bool advertised=std::find(begin,end,level)!=end;
            std::printf("family=%u requested=%d advertised=%d result=%d\n",
                        family,use_default?0:int(level),int(advertised),int(rc));
            if (rc==VK_SUCCESS) {
                VkQueue handle{};
                vkGetDeviceQueue(device,family,0,&handle);
                vkDestroyDevice(device,nullptr);
                require(handle!=VK_NULL_HANDLE,"missing queue");
            }
            // Project contract for the current driver and an unchanged kernel mask.
            require(rc==(advertised ? VK_SUCCESS : VK_ERROR_NOT_PERMITTED),
                    "unexpected global priority result");
            return rc;
        };
        create(VK_QUEUE_GLOBAL_PRIORITY_MEDIUM,true);
        // Only permission denial permits the runtime to retry at a lower level.
        for (auto requested : {VK_QUEUE_GLOBAL_PRIORITY_REALTIME,VK_QUEUE_GLOBAL_PRIORITY_HIGH,
                               VK_QUEUE_GLOBAL_PRIORITY_MEDIUM}) {
            if (create(requested)==VK_SUCCESS) break;
        }
        for (auto level : levels) create(level);
    }
    require(found>0,"no compute family");
}
int main() try {
    probe(true);
    probe(false);
    std::puts("PRIORITY_PASS modes=2 submissions=0");
    return 0;
} catch (const std::exception &error) {
    std::fprintf(stderr,"PRIORITY_FAIL %s\n",error.what());
    return 1;
}
