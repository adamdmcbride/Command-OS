// SPDX-License-Identifier: MIT
#include <vulkan/vulkan.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static void require(bool cond,const char *msg){
   if(!cond){fprintf(stderr,"FAIL %s\n",msg);exit(1);}
}
#define VK(call) do{ VkResult r=(call);if(r!=VK_SUCCESS){fprintf(stderr,"%s returned %d\n",#call,r);exit(2);} }while(0)
int main(){
   setbuf(stdout,nullptr);

   VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
   app.pApplicationName="Iris mixed fills";app.apiVersion=VK_API_VERSION_1_3;
   VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ic.pApplicationInfo=&app;
   VkInstance instance;VK(vkCreateInstance(&ic,nullptr,&instance));
   uint32_t n=1;VkPhysicalDevice gpu;VK(vkEnumeratePhysicalDevices(instance,&n,&gpu));require(n==1,"one device");
   VkPhysicalDeviceProperties prop;vkGetPhysicalDeviceProperties(gpu,&prop);
   require(prop.vendorID==0x8086 && prop.deviceID==0x0a2e,"Iris");
   uint32_t nq=0;vkGetPhysicalDeviceQueueFamilyProperties(gpu,&nq,nullptr);
   std::vector<VkQueueFamilyProperties> queues(nq);vkGetPhysicalDeviceQueueFamilyProperties(gpu,&nq,queues.data());
   VkPhysicalDeviceMemoryProperties mem;vkGetPhysicalDeviceMemoryProperties(gpu,&mem);
    // Keep the instance and its exact ICD live through an independently
    // verified GPU fill. Capability queries alone submit no work.
    uint32_t family=0;
    while(family<queues.size() && !(queues[family].queueFlags&VK_QUEUE_GRAPHICS_BIT)) ++family;
    if(family==queues.size())return 6;
    float priority=1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qi;
    VkDevice dev{};
    if(vkCreateDevice(gpu,&dc,nullptr,&dev)!=VK_SUCCESS)return 7;
    VkQueue queue;vkGetDeviceQueue(dev,family,0,&queue);
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size=4u<<20;bi.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buffer{};
    if(vkCreateBuffer(dev,&bi,nullptr,&buffer)!=VK_SUCCESS)return 8;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev,buffer,&req);
    VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    info.allocationSize=req.size;
    constexpr auto host=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    while(info.memoryTypeIndex<mem.memoryTypeCount &&
          (!(req.memoryTypeBits&(1u<<info.memoryTypeIndex))||
           (mem.memoryTypes[info.memoryTypeIndex].propertyFlags&host)!=host))++info.memoryTypeIndex;
    if(info.memoryTypeIndex>=mem.memoryTypeCount)return 9;
    VkDeviceMemory memory{};
    if(vkAllocateMemory(dev,&info,nullptr,&memory)!=VK_SUCCESS||
       vkBindBufferMemory(dev,buffer,memory,0)!=VK_SUCCESS)return 10;
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pc.queueFamilyIndex=family;
    VkCommandPool pool;
    if(vkCreateCommandPool(dev,&pc,nullptr,&pool)!=VK_SUCCESS)return 11;
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool=pool;ai.commandBufferCount=1;
    VkCommandBuffer cb;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    if(vkAllocateCommandBuffers(dev,&ai,&cb)!=VK_SUCCESS||vkBeginCommandBuffer(cb,&begin)!=VK_SUCCESS)return 12;
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    void *mapped=nullptr;
    if(vkMapMemory(dev,memory,0,bi.size,0,&mapped)!=VK_SUCCESS)return 15;
    std::memset(mapped,0xad,bi.size);
    std::vector<uint32_t> expected(bi.size/4,0xadadadadu);
    for(uint32_t i=0;i<512;i++){
        constexpr uint32_t lengths[]={1024,512,8,16,128,255,254,257,1024,768,32,4,1024,256,1024,1024};
        uint32_t begin=i*2048+((i%16==6)?2:((i%16==7)?1:0));
        uint32_t count=lengths[i%16];
        auto value=0x843fc7d5u^(i*314159u);
        vkCmdFillBuffer(cb,buffer,begin*4,count*4,value);
        std::fill_n(expected.begin()+begin,count,value);
        if(i%67==66)vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       0,0,nullptr,0,nullptr,0,nullptr);
    }
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,nullptr,0,nullptr);
    if(vkEndCommandBuffer(cb)!=VK_SUCCESS)return 13;
    VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    sub.commandBufferCount=1;sub.pCommandBuffers=&cb;
    for(int i=0;i<24;i++)
        if(vkQueueSubmit(queue,1,&sub,VK_NULL_HANDLE)!=VK_SUCCESS||vkQueueWaitIdle(queue)!=VK_SUCCESS)return 14;
    unsigned bad=0;
    for(uint32_t i=0;i<bi.size/4;i++)bad+=static_cast<uint32_t*>(mapped)[i]!=expected[i];
    std::printf("fill_words=1048576 mismatches=%u\n",bad);
    if(bad)return 16;
    vkUnmapMemory(dev,memory);vkDestroyCommandPool(dev,pool,nullptr);
    vkDestroyBuffer(dev,buffer,nullptr);vkFreeMemory(dev,memory,nullptr);vkDestroyDevice(dev,nullptr);
   vkDestroyInstance(instance,nullptr);
   puts("PASS mixed fills 512 regions 24 submits");
}
