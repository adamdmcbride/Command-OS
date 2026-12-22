// SPDX-License-Identifier: MIT
// A CPU Vulkan reference for the pager's host-import and fence protocol.
// This deliberately requires a CPU device. It does not exercise i915.
#include "anv_hsw_pager.hpp"
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr,"line %d failed: %s\n",__LINE__,#x); std::exit(1); } } while(0)
#define VK(x) REQUIRE((x)==VK_SUCCESS)

int main(int argc,char **argv) {
    REQUIRE(argc==2);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo=&app;
    VkInstance instance{};
    VK(vkCreateInstance(&info,nullptr,&instance));
    VkPhysicalDevice cpu{};
    uint32_t n=1;
    VK(vkEnumeratePhysicalDevices(instance,&n,&cpu));
    REQUIRE(n==1);
    VkPhysicalDeviceExternalMemoryHostPropertiesEXT limits{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&limits};
    vkGetPhysicalDeviceProperties2(cpu,&props);
    REQUIRE(props.properties.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU);
    std::printf("CPU reference device=%s\n",props.properties.deviceName);
    vkGetPhysicalDeviceQueueFamilyProperties(cpu,&n,nullptr);
    std::vector<VkQueueFamilyProperties> queues(n);
    vkGetPhysicalDeviceQueueFamilyProperties(cpu,&n,queues.data());
    uint32_t family=0;
    while(family<n && !(queues[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
    REQUIRE(family<n);
    const float priority=1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex=family;
    qi.queueCount=1;
    qi.pQueuePriorities=&priority;
    const char *ext=VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dc.queueCreateInfoCount=1;
    dc.pQueueCreateInfos=&qi;
    dc.enabledExtensionCount=1;
    dc.ppEnabledExtensionNames=&ext;
    VkDevice dev{};
    VK(vkCreateDevice(cpu,&dc,nullptr,&dev));
    VkQueue queue{};
    vkGetDeviceQueue(dev,family,0,&queue);
    const auto query=reinterpret_cast<PFN_vkGetMemoryHostPointerPropertiesEXT>(
        vkGetDeviceProcAddr(dev,"vkGetMemoryHostPointerPropertiesEXT"));
    REQUIRE(query);
    constexpr auto handle=VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
    constexpr VkDeviceSize bytes=64ull<<20;
    constexpr auto usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkPhysicalDeviceExternalBufferInfo in{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO};
    in.usage=usage;
    in.handleType=handle;
    VkExternalBufferProperties out{VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES};
    vkGetPhysicalDeviceExternalBufferProperties(cpu,&in,&out);
    auto features=out.externalMemoryProperties.externalMemoryFeatures;
    REQUIRE(features & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT);
    REQUIRE(!(features & VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT));
    VkExternalMemoryBufferCreateInfo eb{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO};
    eb.handleTypes=handle;
    VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,&eb};
    bc.size=bytes;
    bc.usage=usage;
    VkBuffer buffer{};
    VK(vkCreateBuffer(dev,&bc,nullptr,&buffer));
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(dev,buffer,&req);
    hsw::Pager pager;
    REQUIRE(!pager.init(req.size,argv[1]));
    auto *base=static_cast<uint32_t*>(pager.address());
    auto align=limits.minImportedHostPointerAlignment;
    REQUIRE(align && !(uintptr_t(base)%align) && !(req.size%align));
    VkMemoryHostPointerPropertiesEXT types{VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT};
    VK(query(dev,handle,base,&types));
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(cpu,&memory);
    VkImportMemoryHostPointerInfoEXT import{VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT};
    import.handleType=handle;
    import.pHostPointer=base;
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&import};
    alloc.allocationSize=req.size;
    constexpr auto flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    while(alloc.memoryTypeIndex<memory.memoryTypeCount) {
        const auto i=alloc.memoryTypeIndex;
        if ((req.memoryTypeBits & types.memoryTypeBits & (1u<<i)) &&
            (memory.memoryTypes[i].propertyFlags & flags)==flags) break;
        ++alloc.memoryTypeIndex;
    }
    REQUIRE(alloc.memoryTypeIndex<memory.memoryTypeCount);
    VkDeviceMemory mem{};
    VK(vkAllocateMemory(dev,&alloc,nullptr,&mem));
    VK(vkBindBufferMemory(dev,buffer,mem,0));
    VkCommandPoolCreateInfo poolinfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolinfo.queueFamilyIndex=family;
    VkCommandPool pool{};
    VK(vkCreateCommandPool(dev,&poolinfo,nullptr,&pool));
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool=pool;
    ai.commandBufferCount=1;
    VkCommandBuffer cmd{};
    VK(vkAllocateCommandBuffers(dev,&ai,&cmd));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cmd,&begin));
    VkBufferCopy region{0,bytes/2,bytes/2};
    vkCmdCopyBuffer(cmd,buffer,buffer,1,&region);
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&barrier,0,nullptr,0,nullptr);
    VK(vkEndCommandBuffer(cmd));
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence{};
    VK(vkCreateFence(dev,&fi,nullptr,&fence));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount=1;
    submit.pCommandBuffers=&cmd;
    constexpr uint32_t half=bytes/8;
    for (uint32_t round=0;round<3;++round) {
        auto word=[round](uint32_t i){return i*2654435761u+round;};
        pager.host(true);
        for (uint32_t i=0;i<half;++i) {
            base[i]=word(i);
            base[half+i]=~word(i);
        }
        pager.host(false);
        REQUIRE(!pager.retire([](){return true;}));
        VK(vkResetFences(dev,1,&fence));
        VK(vkQueueSubmit(queue,1,&submit,fence));
        pager.gpu_use();
        VK(vkWaitForFences(dev,1,&fence,VK_TRUE,10000000000ull));
        REQUIRE(!pager.retire([&](){return vkGetFenceStatus(dev,fence)==VK_SUCCESS;}));
        REQUIRE(pager.address()==base);
        pager.host(true);
        for (uint32_t i=0;i<half;++i)
            REQUIRE(base[i]==word(i) && base[half+i]==word(i));
        pager.host(false);
    }
    vkDestroyFence(dev,fence,nullptr);
    vkDestroyCommandPool(dev,pool,nullptr);
    vkDestroyBuffer(dev,buffer,nullptr);
    vkFreeMemory(dev,mem,nullptr);
    vkDestroyDevice(dev,nullptr);
    vkDestroyInstance(instance,nullptr);
    std::puts("PASS CPU host import transfers=3 fence_checks=3 retirements=6 words=50331648");
}
