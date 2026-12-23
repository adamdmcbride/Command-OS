// SPDX-License-Identifier: MIT
// No-device queue trace only. Separate binary. Never stage on the Pi.

#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cstdint>
#include <array>
#include <vector>
#define MUST(t) do {if(!(t)){fprintf(stderr,"REJECT %d %s\n",__LINE__,#t);return 2;}}while(0)
#define OK(t) do {VkResult rc=(t);if(rc!=VK_SUCCESS){fprintf(stderr,"VK %d %s %d\n",__LINE__,#t,int(rc));return 3;}}while(0)
// The shim cannot import host pages. Use two real ordinary buffer objects
// to inspect the same transfer geometry without any queue submission.
template<class T> static T info(VkStructureType tag){ T v{}; v.sType=tag; return v; }
constexpr VkBufferUsageFlags usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;

static int record(VkDevice dev, uint32_t family, bool control) {
    const uint32_t bytes = control ? 65540 : 65536;
    VkDeviceMemory memory[2]{};
    VkBuffer buffers[2]{};
    for(unsigned i=0;i<2;i++){
        auto shape=info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        shape.size=bytes; shape.usage=usage;
        OK(vkCreateBuffer(dev,&shape,nullptr,&buffers[i]));
        VkMemoryRequirements r{};
        vkGetBufferMemoryRequirements(dev,buffers[i],&r);
        std::printf("BUFFER %u bytes=%llu mask=%u\n",i,(unsigned long long)r.size,r.memoryTypeBits);
        MUST((r.memoryTypeBits&1u) && r.size==65792);
        auto ai=info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        ai.allocationSize=r.size; ai.memoryTypeIndex=0;
        OK(vkAllocateMemory(dev,&ai,nullptr,&memory[i]));
        OK(vkBindBufferMemory(dev,buffers[i],memory[i],0));
    }
    auto pc=info<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    pc.queueFamilyIndex=family;pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool{};
    OK(vkCreateCommandPool(dev,&pc,nullptr,&pool));
    auto ca=info<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    ca.commandPool=pool; ca.commandBufferCount=1;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    VkCommandBuffer cmd{};
    OK(vkAllocateCommandBuffers(dev,&ca,&cmd));
    for(unsigned step=0;step<10;step++){
        if(step) OK(vkResetCommandBuffer(cmd,0));
        const unsigned src=step%2,dst=1-src;
        std::printf("COPY %u %u %u %u\n",step,src,dst,bytes);
        auto begin=info<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        OK(vkBeginCommandBuffer(cmd,&begin));
        auto barrier=info<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
        barrier.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,
                             1,&barrier,0,nullptr,0,nullptr);
        VkBufferCopy copy{0,0,bytes};
        vkCmdCopyBuffer(cmd,buffers[src],buffers[dst],1,&copy);
        barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,
                             1,&barrier,0,nullptr,0,nullptr);
        OK(vkEndCommandBuffer(cmd));
    }
    vkDestroyCommandPool(dev,pool,nullptr);
    for(unsigned i=0;i<2;i++){
        vkDestroyBuffer(dev,buffers[i],nullptr);
        vkFreeMemory(dev,memory[i],nullptr);
    }
    return 0;
}
int main(int argc,char **argv){
    MUST(argc==2 && (!strcmp(argv[1],"target") || !strcmp(argv[1],"split")));
    MUST(access("/dev/dri",F_OK)==-1 && errno==ENOENT);
    alarm(30);
    VkApplicationInfo app{};app.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName="record";app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo ic{};ic.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;ic.pApplicationInfo=&app;
    VkInstance inst{};OK(vkCreateInstance(&ic,nullptr,&inst));

    uint32_t count=1;VkPhysicalDevice pd{};OK(vkEnumeratePhysicalDevices(inst,&count,&pd));
    MUST(count==1&&pd);VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(pd,&props);
    printf("DEVICE name=%s vendor=%x api=%u.%u.%u driver=%u\n",props.deviceName,props.vendorID,
           VK_VERSION_MAJOR(props.apiVersion),VK_VERSION_MINOR(props.apiVersion),VK_VERSION_PATCH(props.apiVersion),props.driverVersion);

    MUST(props.vendorID==0x14e4 && !strncmp(props.deviceName,"V3D",3) && getenv("LD_PRELOAD") && strstr(getenv("LD_PRELOAD"),"libv3d_noop_drm_shim.so"));
    count=0;vkGetPhysicalDeviceQueueFamilyProperties(pd,&count,nullptr);MUST(count&&count<32);
    std::vector<VkQueueFamilyProperties> q(count);vkGetPhysicalDeviceQueueFamilyProperties(pd,&count,q.data());
    uint32_t family=0;while(family<count && !(q[family].queueFlags&VK_QUEUE_GRAPHICS_BIT))family++;MUST(family<count);
    float priority=0.5f;
    VkDeviceQueueCreateInfo qc{};qc.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qc.queueFamilyIndex=family;qc.queueCount=1;qc.pQueuePriorities=&priority;
    VkDeviceCreateInfo dc{};dc.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qc;
    MUST(props.apiVersion>=VK_API_VERSION_1_2);
    VkDevice dev{};OK(vkCreateDevice(pd,&dc,nullptr,&dev));
    if(record(dev,family,!strcmp(argv[1],"split")))return 4;
    vkDestroyDevice(dev,nullptr);
    vkDestroyInstance(inst,nullptr);
    puts("RECORD_ONLY imports=0 submits=0");
}
