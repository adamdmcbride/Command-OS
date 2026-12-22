#include <vulkan/vulkan.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include <atomic>
#include <cstring>
#include <set>
#include <array>
using namespace std::chrono;

static void check(VkResult r,const char* call){
    if(r!=VK_SUCCESS){std::fprintf(stderr,"%s failed %d\n",call,int(r));std::exit(3);}
}
#define OK(f) check(f,#f)
int main(){
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName="HSW14 arena reuse";app.apiVersion=VK_API_VERSION_1_3;
    VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ii.pApplicationInfo=&app;
    VkInstance instance;OK(vkCreateInstance(&ii,nullptr,&instance));
    uint32_t n=0;OK(vkEnumeratePhysicalDevices(instance,&n,nullptr));if(n!=1)return 4;
    VkPhysicalDevice pd;OK(vkEnumeratePhysicalDevices(instance,&n,&pd));
    VkPhysicalDeviceProperties prop{};vkGetPhysicalDeviceProperties(pd,&prop);
    std::printf("%s %x:%x\n",prop.deviceName,prop.vendorID,prop.deviceID);
    if(prop.vendorID!=0x8086||prop.deviceID!=0xa2e||!std::strstr(prop.deviceName,"5100"))return 5;
    vkGetPhysicalDeviceQueueFamilyProperties(pd,&n,nullptr);
    std::vector<VkQueueFamilyProperties> fam(n);vkGetPhysicalDeviceQueueFamilyProperties(pd,&n,fam.data());
    uint32_t q=0;while(q<n&&!(fam[q].queueFlags&VK_QUEUE_GRAPHICS_BIT))++q;if(q==n)return 6;
    float priority=0.5f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex=q;qi.queueCount=1;qi.pQueuePriorities=&priority;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;
    VkPhysicalDeviceBufferDeviceAddressFeatures addr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
    addr.bufferDeviceAddress=VK_TRUE;di.pNext=&addr;
    VkDevice dev;OK(vkCreateDevice(pd,&di,nullptr,&dev));VkQueue queue;vkGetDeviceQueue(dev,q,0,&queue);
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.queueFamilyIndex=q;pi.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool;OK(vkCreateCommandPool(dev,&pi,nullptr,&pool));
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=pool;ai.commandBufferCount=1;
    VkCommandBuffer cmd; OK(vkAllocateCommandBuffers(dev,&ai,&cmd));
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pd,&mp);
    struct Block {VkBuffer b{}; VkDeviceMemory m{}; uint64_t base{}; uint32_t pattern{};};
    std::vector<Block> blocks(1536);
    std::set<uint64_t> pages;
    auto make=[&](Block &b,uint32_t tag){
        VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        ci.size=4096;
        ci.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        OK(vkCreateBuffer(dev,&ci,nullptr,&b.b));
        VkMemoryRequirements req;vkGetBufferMemoryRequirements(dev,b.b,&req);
        VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
        flags.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.pNext=&flags;alloc.allocationSize=req.size;
        constexpr unsigned mask=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        uint32_t i=0;
        for(;i<mp.memoryTypeCount;++i)
            if((req.memoryTypeBits&(1u<<i)) && (mp.memoryTypes[i].propertyFlags&mask)==mask)break;
        if(i==mp.memoryTypeCount || req.size!=4096)std::exit(7);
        alloc.memoryTypeIndex=i;
        VkResult r=vkAllocateMemory(dev,&alloc,nullptr,&b.m);
        if(r==VK_ERROR_OUT_OF_DEVICE_MEMORY){vkDestroyBuffer(dev,b.b,nullptr);b={};return false;}
        OK(r);OK(vkBindBufferMemory(dev,b.b,b.m,0));
        VkBufferDeviceAddressInfo query{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
        query.buffer=b.b;
        b.base=vkGetBufferDeviceAddress(dev,&query);b.pattern=tag;
        if((b.base>>32)!=1 || uint32_t(b.base)<65536 || (b.base&4095) ||
           b.base%req.alignment || !pages.insert(b.base).second)std::exit(8);
        return true;
    };
    auto drop=[&](Block &b){
        if(!pages.erase(b.base))std::exit(9);
        vkDestroyBuffer(dev,b.b,nullptr);vkFreeMemory(dev,b.m,nullptr);b={};
    };
    size_t count=0;
    for(;count<blocks.size() && make(blocks[count],0x10100000+count);++count){}
    if(!count)return 10;
    unsigned long checked=0;
    for(unsigned round=0;round<3;++round){
        OK(vkResetCommandBuffer(cmd,0));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        OK(vkBeginCommandBuffer(cmd,&bi));
        for(size_t i=0;i<count;++i){
            Block &b=blocks[i];
            if(round){
                if(i%2!=round-1)continue;
                drop(b);if(!make(b,(0x10100000u<<round)+i))return 11;
            }
            vkCmdFillBuffer(cmd,b.b,0,4096,b.pattern);
        }
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;mb.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,nullptr,0,nullptr);
        OK(vkEndCommandBuffer(cmd));
        VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};sub.commandBufferCount=1;sub.pCommandBuffers=&cmd;
        OK(vkQueueSubmit(queue,1,&sub,VK_NULL_HANDLE)); OK(vkQueueWaitIdle(queue));
        for(size_t i=0;i<count;++i){
            void *ptr=nullptr;auto &b=blocks[i];OK(vkMapMemory(dev,b.m,0,4096,0,&ptr));
            for(int k=0;k<1024;++k){
                if(static_cast<uint32_t*>(ptr)[k]!=b.pattern)return 12;
                ++checked;
            }
            vkUnmapMemory(dev,b.m);
        }
    }
    vkDestroyCommandPool(dev,pool,nullptr);
    for(size_t i=0;i<count;++i)drop(blocks[i]);
    vkDestroyDevice(dev,nullptr);vkDestroyInstance(instance,nullptr);
    std::printf("live=%zu verified_words=%lu\n", count,checked);
    bool pack=std::getenv("HASVK_HSW_PACK") && !std::strcmp(std::getenv("HASVK_HSW_PACK"),"1");
    return count==(pack?1536:1023)?0:13;
}
