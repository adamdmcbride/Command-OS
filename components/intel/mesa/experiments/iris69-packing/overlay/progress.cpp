// A host event must gate following device commands even if submit returns immediately.
// The independent host signal also allows a driver to block inside QueueSubmit.
#include <vulkan/vulkan.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include <atomic>
#include <cstring>
using namespace std::chrono_literals;
static void check(VkResult r,const char* call){
    if(r!=VK_SUCCESS){std::fprintf(stderr,"%s failed %d\n",call,int(r));std::exit(3);}
}
#define OK(f) check(f,#f)
int main(){
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName="HSW14 event ordering";app.apiVersion=VK_API_VERSION_1_3;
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
    VkPhysicalDeviceSynchronization2Features sync{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES};
    sync.synchronization2=VK_TRUE;di.pNext=&sync;
    VkDevice dev;OK(vkCreateDevice(pd,&di,nullptr,&dev));VkQueue queue;vkGetDeviceQueue(dev,q,0,&queue);
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.queueFamilyIndex=q;pi.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool;OK(vkCreateCommandPool(dev,&pi,nullptr,&pool));
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=pool;ai.commandBufferCount=1;
    VkCommandBuffer cb;OK(vkAllocateCommandBuffers(dev,&ai,&cb));
    VkEventCreateInfo ei{VK_STRUCTURE_TYPE_EVENT_CREATE_INFO};
    VkEvent gate,marker;OK(vkCreateEvent(dev,&ei,nullptr,&gate));OK(vkCreateEvent(dev,&ei,nullptr,&marker));
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};VkFence fence;OK(vkCreateFence(dev,&fi,nullptr,&fence));
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VkEvent other;OK(vkCreateEvent(dev,&ei,nullptr,&other));
    VkCommandBuffer sec;ai.level=VK_COMMAND_BUFFER_LEVEL_SECONDARY;
    OK(vkAllocateCommandBuffers(dev,&ai,&sec));
    VkCommandBufferInheritanceInfo inheritance{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO};
    VkEvent gates[2]={gate,other};
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask=VK_PIPELINE_STAGE_2_HOST_BIT;b.dstStageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkDependencyInfo ds[2]={};
    for(auto &d:ds){d.sType=VK_STRUCTURE_TYPE_DEPENDENCY_INFO;d.memoryBarrierCount=1;d.pMemoryBarriers=&b;}
    VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO}; cbi.commandBuffer=cb;
    VkSubmitInfo2 info2{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};info2.commandBufferInfoCount=1;info2.pCommandBufferInfos=&cbi;
    VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};info.commandBufferCount=1;info.pCommandBuffers=&cb;
    std::setbuf(stdout,nullptr);
    int trials=0;
    for (int mode : {0,1,2,3,4,0}){
        OK(vkResetCommandBuffer(cb,0)); OK(vkResetCommandBuffer(sec,0));
        bi.pInheritanceInfo=nullptr; OK(vkBeginCommandBuffer(cb,&bi));
        bool secondary=mode==2||mode==3;
        bool modern=mode&1;
        auto dst=secondary?sec:cb;
        if(secondary){bi.pInheritanceInfo=&inheritance;OK(vkBeginCommandBuffer(sec,&bi));}
        if(mode<4){
            if(modern) vkCmdWaitEvents2(dst,2,gates,ds);
            else vkCmdWaitEvents(dst,2,gates,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,nullptr,0,nullptr,0,nullptr);
        }
        if(secondary){OK(vkEndCommandBuffer(sec));vkCmdExecuteCommands(cb,1,&sec);}
        vkCmdSetEvent(cb,marker,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        OK(vkEndCommandBuffer(cb));
        for(int i=0;i<4;i++){
            OK(vkResetFences(dev,1,&fence));OK(vkResetEvent(dev,gate));OK(vkResetEvent(dev,other));OK(vkResetEvent(dev,marker));
            if(i==0&&mode<4){OK(vkSetEvent(dev,gate));OK(vkSetEvent(dev,other));}
            auto begin=std::chrono::steady_clock::now();
            if(modern) {OK(vkQueueSubmit2(queue,1,&info2,fence));} else {OK(vkQueueSubmit(queue,1,&info,fence));}
            auto us=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count();
            if(mode<4&&i){
                for(int k=0;k<2;k++){
                    if(vkWaitForFences(dev,1,&fence,VK_TRUE,15000000)!=VK_TIMEOUT||vkGetEventStatus(dev,marker)!=VK_EVENT_RESET)return 10+k;
                    OK(vkSetEvent(dev,gates[(k+i)%2]));
                }
            }
            OK(vkWaitForFences(dev,1,&fence,VK_TRUE,2000000000));
            if(vkGetEventStatus(dev,marker)!=VK_EVENT_SET)return 12;
            std::printf("mode=%d trial=%d submit_us=%lld ok\n",mode,i,(long long)us);
            trials++;
        }
    }
    std::printf("trials=%d\n",trials);
    vkDestroyEvent(dev,other,nullptr);
    vkDestroyCommandPool(dev,pool,nullptr);vkDestroyFence(dev,fence,nullptr);
    vkDestroyEvent(dev,marker,nullptr);vkDestroyEvent(dev,gate,nullptr);
    vkDestroyDevice(dev,nullptr);vkDestroyInstance(instance,nullptr);
    return trials==24?0:1;
}

