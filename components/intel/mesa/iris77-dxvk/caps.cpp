// SPDX-License-Identifier: MIT
// Native preflight for DXVK v3.2.1. No Vulkan version or feature overrides.
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstring>
#include <vector>

int main() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion=VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo=&app;
    VkInstance instance{};
    if(vkCreateInstance(&info,nullptr,&instance)!=VK_SUCCESS) return 2;
    uint32_t count=1;
    VkPhysicalDevice gpu{};
    if(vkEnumeratePhysicalDevices(instance,&count,&gpu)!=VK_SUCCESS||count!=1) return 3;
    VkPhysicalDeviceProperties p{};
    vkGetPhysicalDeviceProperties(gpu,&p);
    std::printf("bits=%zu pci=%04x:%04x name=%s api=%u.%u.%u push=%u\n",
        sizeof(void*)*8,p.vendorID,p.deviceID,p.deviceName,
        VK_API_VERSION_MAJOR(p.apiVersion),VK_API_VERSION_MINOR(p.apiVersion),
        VK_API_VERSION_PATCH(p.apiVersion),p.limits.maxPushConstantsSize);
    if(p.vendorID!=0x8086||p.deviceID!=0x0a2e) return 4;
    uint32_t n=0;
    if(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&n,nullptr)!=VK_SUCCESS) return 5;
    std::vector<VkExtensionProperties> extensions(n);
    if(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&n,extensions.data())!=VK_SUCCESS) return 6;
    auto has=[&](const char* s) {
        for(const auto& ext:extensions) if(!std::strcmp(s,ext.extensionName))return true;
        return false;
    };
    VkPhysicalDeviceMaintenance6FeaturesKHR khrMaintenance6{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_6_FEATURES_KHR};
    VkPhysicalDeviceMaintenance5FeaturesKHR khrMaintenance5{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR,&khrMaintenance6};
    VkPhysicalDeviceRobustness2FeaturesEXT extRobustness2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT,&khrMaintenance5};
    VkPhysicalDeviceDepthClipEnableFeaturesEXT extDepthClipEnable{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT,&extRobustness2};
    VkPhysicalDeviceVulkan13Features vk13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,&extDepthClipEnable};
    VkPhysicalDeviceVulkan12Features vk12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,&vk13};
    VkPhysicalDeviceVulkan11Features vk11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,&vk12};
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&vk11};
    vkGetPhysicalDeviceFeatures2(gpu,&features);
    uint32_t nq=0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&nq,nullptr);
    std::vector<VkQueueFamilyProperties> queues(nq);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&nq,queues.data());
    bool graphics=false;
    for(const auto& q:queues) graphics|=(q.queueFlags&VK_QUEUE_GRAPHICS_BIT)!=0 && q.queueCount;
    int checks=0,missing=0;
    auto check=[&](const char* name,bool ok) {
        ++checks;
        if(!ok){std::printf("missing %s\n",name);++missing;}
    };
#define CHECK(x) check(#x,!!(x))
    CHECK(graphics);
    CHECK(p.apiVersion>=VK_API_VERSION_1_3);
    // Use the conventional push-constant path. Descriptor heaps aren't required.
    CHECK(p.limits.maxPushConstantsSize>=256);
    for(auto ext:{"VK_EXT_depth_clip_enable","VK_EXT_robustness2","VK_KHR_maintenance5",
                  "VK_KHR_maintenance6","VK_KHR_load_store_op_none","VK_KHR_swapchain"})
        check(ext,has(ext));
    CHECK(features.features.depthBiasClamp);
    CHECK(features.features.depthClamp);
    CHECK(features.features.dualSrcBlend);
    CHECK(features.features.fillModeNonSolid);
    CHECK(features.features.fragmentStoresAndAtomics);
    CHECK(features.features.fullDrawIndexUint32);
    CHECK(features.features.geometryShader);
    CHECK(features.features.imageCubeArray);
    CHECK(features.features.independentBlend);
    CHECK(features.features.multiDrawIndirect);
    CHECK(features.features.multiViewport);
    CHECK(features.features.occlusionQueryPrecise);
    CHECK(features.features.robustBufferAccess);
    CHECK(features.features.sampleRateShading);
    CHECK(features.features.samplerAnisotropy);
    CHECK(features.features.shaderClipDistance);
    CHECK(features.features.shaderCullDistance);
    CHECK(features.features.shaderImageGatherExtended);
    CHECK(features.features.shaderInt16);
    CHECK(features.features.shaderInt64);
    CHECK(features.features.shaderSampledImageArrayDynamicIndexing);
    CHECK(features.features.textureCompressionBC);
    CHECK(vk11.shaderDrawParameters);
    CHECK(vk11.storageBuffer16BitAccess);
    CHECK(vk12.bufferDeviceAddress);
    CHECK(vk12.descriptorIndexing);
    CHECK(vk12.storageBuffer8BitAccess);
    CHECK(vk12.descriptorBindingSampledImageUpdateAfterBind);
    CHECK(vk12.descriptorBindingUpdateUnusedWhilePending);
    CHECK(vk12.descriptorBindingPartiallyBound);
    CHECK(vk12.hostQueryReset);
    CHECK(vk12.runtimeDescriptorArray);
    CHECK(vk12.samplerMirrorClampToEdge);
    CHECK(vk12.scalarBlockLayout);
    CHECK(vk12.shaderInt8);
    CHECK(vk12.timelineSemaphore);
    CHECK(vk12.uniformBufferStandardLayout);
    CHECK(vk12.vulkanMemoryModel);
    CHECK(vk13.inlineUniformBlock);
    CHECK(vk13.computeFullSubgroups);
    CHECK(vk13.dynamicRendering);
    CHECK(vk13.maintenance4);
    CHECK(vk13.shaderDemoteToHelperInvocation);
    CHECK(vk13.shaderZeroInitializeWorkgroupMemory);
    CHECK(vk13.subgroupSizeControl);
    CHECK(vk13.synchronization2);
    CHECK(extDepthClipEnable.depthClipEnable);
    CHECK(extRobustness2.robustBufferAccess2);
    CHECK(extRobustness2.nullDescriptor);
    CHECK(khrMaintenance5.maintenance5);
    CHECK(khrMaintenance6.maintenance6);
    std::printf("checks=%d missing=%d descriptorIndexing=%d storageBuffer8BitAccess=%d\n",
        checks,missing,vk12.descriptorIndexing,vk12.storageBuffer8BitAccess);
    vkDestroyInstance(instance,nullptr);
    return missing?10:0;
}
