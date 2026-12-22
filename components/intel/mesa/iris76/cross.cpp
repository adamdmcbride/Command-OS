// SPDX-License-Identifier: MIT
// Exercise HasVK buffer addresses and descriptor boundaries. Only "gpu"
// or "reference" executes a shader and requires full readback.
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d failed: %s\n",__LINE__,#x); std::exit(1); } } while(0)
#define CALL(x) do { auto result=(x); if (result!=VK_SUCCESS) { std::fprintf(stderr,"line %d %s returned %d\n",__LINE__,#x,int(result)); std::exit(1); } } while(0)

using U = uint32_t;
using D = VkDeviceAddress;
struct Args { D ptr; U delta,first; };
static_assert(sizeof(Args)==16 && offsetof(Args,first)==12);
constexpr U count=1u<<16, bytes=96u<<20;
constexpr U delta=(16u<<20)/4;
constexpr U first=(64u<<20)/4-count/2;
constexpr D base=UINT64_C(0x00001234ff000000);
static U pattern(U i){return i*2654435761u+0x372621u;}

int main(int argc,char **argv) {
    CHECK(argc==3 || (argc==4 && std::string(argv[3])=="repeat"));
    const std::string mode=argv[2];
    const bool cpu=mode=="reference", legacy=mode=="legacy";
    const bool execute=cpu || mode=="gpu";
    const U rounds=argc==4?128:1;
    CHECK(execute || rounds==1);
    CHECK(execute || mode=="offline" || legacy);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ic.pApplicationInfo=&app;
    VkInstance instance{};
    CALL(vkCreateInstance(&ic,nullptr,&instance));
    VkPhysicalDevice gpu{};
    U n=1;
    CALL(vkEnumeratePhysicalDevices(instance,&n,&gpu));
    CHECK(n==1);
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(gpu,&props);
    if(cpu) CHECK(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU);
    else CHECK(props.vendorID==0x8086 && props.deviceID==0x0a2e);
    CHECK(props.limits.maxStorageBufferRange>=bytes);
    VkPhysicalDeviceBufferDeviceAddressFeatures bda{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&bda};
    vkGetPhysicalDeviceFeatures2(gpu,&features);
    CHECK(bda.bufferDeviceAddress && (cpu || bda.bufferDeviceAddressCaptureReplay));
    bda.bufferDeviceAddressCaptureReplay=!cpu;
    bda.bufferDeviceAddressMultiDevice=false;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,families.data());
    U family=0;
    while (family<n && !(families[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) ++family;
    CHECK(family<n);
    float priority=1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex=family;
    qi.queueCount=1;
    qi.pQueuePriorities=&priority;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,&bda};
    dc.queueCreateInfoCount=1;
    dc.pQueueCreateInfos=&qi;
    VkDevice dev{};
    CALL(vkCreateDevice(gpu,&dc,nullptr,&dev));
    VkQueue queue{};
    vkGetDeviceQueue(dev,family,0,&queue);

    VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bc.size=bytes;
    bc.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    VkBuffer buffer{};
    CALL(vkCreateBuffer(dev,&bc,nullptr,&buffer));
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(dev,buffer,&req);
    VkPhysicalDeviceMemoryProperties types{};
    vkGetPhysicalDeviceMemoryProperties(gpu,&types);
    VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    flags.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    if (!cpu) flags.flags|=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT;
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&flags};
    ai.allocationSize=req.size;
    constexpr U coherent=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (;ai.memoryTypeIndex<types.memoryTypeCount;++ai.memoryTypeIndex) {
        if ((req.memoryTypeBits & (1u<<ai.memoryTypeIndex)) &&
            (types.memoryTypes[ai.memoryTypeIndex].propertyFlags & coherent)==coherent) break;
    }
    CHECK(ai.memoryTypeIndex<types.memoryTypeCount);
    VkDeviceMemory mem{};
    CALL(vkAllocateMemory(dev,&ai,nullptr,&mem));
    CALL(vkBindBufferMemory(dev,buffer,mem,0));
    VkBufferDeviceAddressInfo bi{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    bi.buffer=buffer;
    const D addr=vkGetBufferDeviceAddress(dev,&bi);
    const D dst=addr+4*delta;
    CHECK(addr!=0 && dst>addr);
    VkDeviceMemoryOpaqueCaptureAddressInfo capture{VK_STRUCTURE_TYPE_DEVICE_MEMORY_OPAQUE_CAPTURE_ADDRESS_INFO};
    capture.memory=mem;
    D token=0;
    std::printf("mode=%s abi=%zu device=%04x:%04x cache=",mode.c_str(),sizeof(void*)*8,props.vendorID,props.deviceID);
    for (auto b:props.pipelineCacheUUID) std::printf("%02x",b);
    std::printf("\naddress=%016llx destination=%016llx\n",(unsigned long long)addr,(unsigned long long)dst);
    if (!cpu) {
        token=vkGetDeviceMemoryOpaqueCaptureAddress(dev,&capture);
        CHECK(token==addr);
        if (legacy) CHECK((addr>>32)==1 && (dst>>32)==1);
        else CHECK(addr>=base+65536 && (addr>>32)==0x1234 && (dst>>32)==0x1235 && U(dst)<U(addr));
    }
    VkDescriptorSetLayoutBinding binding{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    sl.bindingCount=1;
    sl.pBindings=&binding;
    VkDescriptorSetLayout layout{};
    CALL(vkCreateDescriptorSetLayout(dev,&sl,nullptr,&layout));
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Args)};
    VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    lc.setLayoutCount=lc.pushConstantRangeCount=1;
    lc.pSetLayouts=&layout;
    lc.pPushConstantRanges=&range;
    VkPipelineLayout pl{};
    CALL(vkCreatePipelineLayout(dev,&lc,nullptr,&pl));
    std::ifstream file(argv[1],std::ios::binary|std::ios::ate);
    auto len=file.tellg();
    CHECK(len>=20 && len<=65536 && len%4==0);
    std::vector<U> words(size_t(len)/4);
    CHECK(file.seekg(0).read(reinterpret_cast<char *>(words.data()),len));
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sm.codeSize=size_t(len);
    sm.pCode=words.data();
    VkShaderModule shader{};
    CALL(vkCreateShaderModule(dev,&sm,nullptr,&shader));
    VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pc.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,shader,"main",nullptr};
    pc.layout=pl;
    VkPipeline pipeline{};
    CALL(vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&pc,nullptr,&pipeline));
    CHECK(pipeline);
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets=poolInfo.poolSizeCount=1;
    poolInfo.pPoolSizes=&size;
    VkDescriptorPool pool{};
    CALL(vkCreateDescriptorPool(dev,&poolInfo,nullptr,&pool));
    VkDescriptorSetAllocateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    setInfo.descriptorPool=pool;
    setInfo.descriptorSetCount=1;
    setInfo.pSetLayouts=&layout;
    VkDescriptorSet set{};
    CALL(vkAllocateDescriptorSets(dev,&setInfo,&set));
    VkDescriptorBufferInfo db{buffer,0,VK_WHOLE_SIZE};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet=set;
    write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.descriptorCount=1;
    write.pBufferInfo=&db;
    vkUpdateDescriptorSets(dev,1,&write,0,nullptr);
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cp.queueFamilyIndex=family;
    VkCommandPool commands{};
    CALL(vkCreateCommandPool(dev,&cp,nullptr,&commands));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool=commands;
    ca.commandBufferCount=1;
    VkCommandBuffer cmd{};
    CALL(vkAllocateCommandBuffers(dev,&ca,&cmd));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CALL(vkBeginCommandBuffer(cmd,&begin));
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pl,0,1,&set,0,nullptr);
    const Args push{addr,delta,first-4};
    vkCmdPushConstants(cmd,pl,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
    vkCmdDispatch(cmd,count/64,1,1);
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&barrier,0,nullptr,0,nullptr);
    CALL(vkEndCommandBuffer(cmd));
    if (execute) {
        void *data=nullptr;
        CALL(vkMapMemory(dev,mem,0,VK_WHOLE_SIZE,0,&data));
        auto *mapped=static_cast<U*>(data);
        for(U i=0;i<bytes/4;++i) mapped[i]=i<count ? pattern(i) : 0xdeaddead;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1;
        submit.pCommandBuffers=&cmd;
        // Short submissions can fall between two kernel activity samples.
        // Change the input each time and verify both outputs before reuse.
        for (U round=0;round<rounds;++round) {
            const U salt=(rounds-1-round)*0x11111111u;
            if(rounds>1) for(U i=0;i<count;++i) {
                mapped[i]=pattern(i)^salt;
                mapped[delta+i]=mapped[first+i]=0xdeaddead;
            }
            CALL(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
            CALL(vkQueueWaitIdle(queue));
            if(rounds>1) for(U i=0;i<count;++i) {
                const U expected=pattern(i)^salt;
                CHECK(mapped[i]==expected);
                CHECK(mapped[delta+i]==(expected^0x6895ac3du));
                CHECK(mapped[first+i]==expected*17u+19u);
            }
        }
        if(rounds>1)
            std::printf("verified submissions=%u invocations=%llu\n",rounds,
                        static_cast<unsigned long long>(rounds)*count);
        for(U i=0;i<bytes/4;++i) {
            const U want=i<count?pattern(i):
                 i-delta<count?(pattern(i-delta)^0x6895ac3du):
                 i-first<count?pattern(i-first)*17u+19u:0xdeaddead;
            if(mapped[i]!=want){
                std::fprintf(stderr,"mismatch at %u actual=%08x expected=%08x\n",i,mapped[i],want);
                return 2;
            }
        }
        vkUnmapMemory(dev,mem);
    }
    vkDestroyCommandPool(dev,commands,nullptr);
    vkDestroyDescriptorPool(dev,pool,nullptr);
    vkDestroyPipeline(dev,pipeline,nullptr);
    vkDestroyShaderModule(dev,shader,nullptr);
    vkDestroyPipelineLayout(dev,pl,nullptr);
    vkDestroyDescriptorSetLayout(dev,layout,nullptr);
    vkDestroyBuffer(dev,buffer,nullptr);
    vkFreeMemory(dev,mem,nullptr);
    if(!cpu) {
        VkMemoryOpaqueCaptureAddressAllocateInfo replay{VK_STRUCTURE_TYPE_MEMORY_OPAQUE_CAPTURE_ADDRESS_ALLOCATE_INFO};
        replay.opaqueCaptureAddress=token;
        flags.pNext=&replay;
        CALL(vkAllocateMemory(dev,&ai,nullptr,&mem));
        capture.memory=mem;
        CHECK(vkGetDeviceMemoryOpaqueCaptureAddress(dev,&capture)==token);
        vkFreeMemory(dev,mem,nullptr);
    }
    vkDestroyDevice(dev,nullptr);
    vkDestroyInstance(instance,nullptr);
    std::printf("PASS mode=%s pipeline=1 recorded=1 replay=%u submitted=%u words=%u\n",
                mode.c_str(),unsigned(!cpu),unsigned(execute),execute?bytes/4:0);
}
