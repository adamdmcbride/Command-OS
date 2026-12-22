#include <vulkan/vulkan.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include <atomic>
#include <cstring>
// Test forward progress through three primaries in a single submit.
// The watchdog releases gates even on the older implementation.
#include <array>
using namespace std::chrono;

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
    ai.commandBufferCount=3;
    VkCommandBuffer cmd[3]; OK(vkAllocateCommandBuffers(dev,&ai,cmd));
    VkEventCreateInfo ei{VK_STRUCTURE_TYPE_EVENT_CREATE_INFO};
    VkEvent marker[3],gate[2];
    for(auto &e:marker)OK(vkCreateEvent(dev,&ei,nullptr,&e));
    for(auto &e:gate)OK(vkCreateEvent(dev,&ei,nullptr,&e));
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence done; OK(vkCreateFence(dev,&fi,nullptr,&done));
    VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    barrier.srcStageMask=VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstStageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.memoryBarrierCount=1;dep.pMemoryBarriers=&barrier;
    VkCommandBufferSubmitInfo desc[3]{};
    VkSubmitInfo2 current{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};current.commandBufferInfoCount=3;current.pCommandBufferInfos=desc;
    VkSubmitInfo legacy{VK_STRUCTURE_TYPE_SUBMIT_INFO};legacy.commandBufferCount=3;legacy.pCommandBuffers=cmd;
    int errors=0;
    setbuf(stdout,nullptr);
    for(int modern=0;modern<2;++modern){
        for(unsigned j=0;j<3;j++){
            OK(vkResetCommandBuffer(cmd[j],0));
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            OK(vkBeginCommandBuffer(cmd[j],&bi));
            if(j){
                if(modern)vkCmdWaitEvents2(cmd[j],1,&gate[j-1],&dep);
                else vkCmdWaitEvents(cmd[j],1,&gate[j-1],VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,nullptr,0,nullptr,0,nullptr);
            }
            vkCmdSetEvent(cmd[j],marker[j],VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
            OK(vkEndCommandBuffer(cmd[j]));
            desc[j].sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;desc[j].commandBuffer=cmd[j];
        }
        for(unsigned trial=0;trial<6;trial++){
            for(auto e:marker)OK(vkResetEvent(dev,e));
            for(auto e:gate)OK(vkResetEvent(dev,e));
            OK(vkResetFences(dev,1,&done));
            unsigned ready=trial%3;
            for(unsigned j=0;j<ready;++j)OK(vkSetEvent(dev,gate[j]));
            auto begin=steady_clock::now();
            if(modern)OK(vkQueueSubmit2(queue,1,&current,done));
            else OK(vkQueueSubmit(queue,1,&legacy,done));
            auto us=duration_cast<microseconds>(steady_clock::now()-begin).count();
            int failures=0;
            for(unsigned j=ready;j<2;++j){
                auto until=steady_clock::now()+250ms;
                while(vkGetEventStatus(dev,marker[j])==VK_EVENT_RESET && steady_clock::now()<until)
                    std::this_thread::sleep_for(250us);
                if(vkGetEventStatus(dev,marker[j])!=VK_EVENT_SET)failures++;
                if(vkGetEventStatus(dev,marker[j+1])!=VK_EVENT_RESET || vkGetFenceStatus(dev,done)!=VK_NOT_READY)failures++;
                OK(vkSetEvent(dev,gate[j]));
            }
            OK(vkWaitForFences(dev,1,&done,VK_TRUE,2000000000));
            for(auto e:marker)if(vkGetEventStatus(dev,e)!=VK_EVENT_SET)failures++;
            printf("sync2=%d trial=%u pre=%u submit_us=%lld failures=%d\n",modern,trial,ready,(long long)us,failures);
            errors+=failures;
        }
    }
    vkDestroyCommandPool(dev,pool,nullptr);
    vkDestroyFence(dev,done,nullptr);
    for(auto e:gate)vkDestroyEvent(dev,e,nullptr);
    for(auto e:marker)vkDestroyEvent(dev,e,nullptr);
    vkDestroyDevice(dev,nullptr);vkDestroyInstance(instance,nullptr);
    printf("trials=12 failures=%d\n",errors);return errors?1:0;
}
