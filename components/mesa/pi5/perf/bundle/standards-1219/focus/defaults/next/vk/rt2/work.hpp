// SPDX-License-Identifier: MIT
#pragma once
#include <chrono>
#include <fcntl.h>
#include "rgen.h"
#include "rmiss.h"
#include "rchit.h"
template<class T> static T init(VkStructureType tag){T v{};v.sType=tag;return v;}
struct RayFeatures {
    const char* names[3]={"VK_KHR_acceleration_structure","VK_KHR_deferred_host_operations",
                          "VK_KHR_ray_tracing_pipeline"};
    VkPhysicalDeviceVulkan12Features v{};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR a{};
    VkPhysicalDeviceRayTracingPipelineFeaturesKHR r{};
    void chain(){
        v=init<VkPhysicalDeviceVulkan12Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES);
        a=init<VkPhysicalDeviceAccelerationStructureFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR);
        r=init<VkPhysicalDeviceRayTracingPipelineFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR);
        v.pNext=&a;a.pNext=&r;
    }
    int enable(VkPhysicalDevice pd,VkDeviceCreateInfo& dc) {
        uint32_t n=0;
        OK(vkEnumerateDeviceExtensionProperties(pd,nullptr,&n,nullptr));
        MUST(n && n<1024);
        std::vector<VkExtensionProperties> list(n);
        OK(vkEnumerateDeviceExtensionProperties(pd,nullptr,&n,list.data()));
        MUST(n==list.size());
        for(auto name:names) {
            unsigned count=0;
            for(const auto& e:list)count+=!strcmp(name,e.extensionName);
            MUST(count==1);
        }
        auto f=init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
        chain();f.pNext=&v;
        vkGetPhysicalDeviceFeatures2(pd,&f);
        MUST(v.bufferDeviceAddress && v.descriptorIndexing && a.accelerationStructure && r.rayTracingPipeline);
        auto p=init<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
        auto as=init<VkPhysicalDeviceAccelerationStructurePropertiesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR);
        auto rt=init<VkPhysicalDeviceRayTracingPipelinePropertiesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR);
        p.pNext=&as;as.pNext=&rt;
        vkGetPhysicalDeviceProperties2(pd,&p);
        MUST(as.maxPrimitiveCount>=2 && as.maxGeometryCount && as.maxInstanceCount &&
             as.minAccelerationStructureScratchOffsetAlignment && 256%as.minAccelerationStructureScratchOffsetAlignment==0);
        MUST(rt.maxRayRecursionDepth && rt.maxRayDispatchInvocationCount>=64 &&
             rt.shaderGroupHandleSize==32 && rt.maxShaderGroupStride>=64 &&
             rt.shaderGroupHandleAlignment && 64%rt.shaderGroupHandleAlignment==0 &&
             rt.shaderGroupBaseAlignment && 64%rt.shaderGroupBaseAlignment==0);
        MUST(p.properties.limits.minStorageBufferOffsetAlignment &&
             256%p.properties.limits.minStorageBufferOffsetAlignment==0);
        VkFormatProperties fmt{};
        vkGetPhysicalDeviceFormatProperties(pd,VK_FORMAT_R32G32B32_SFLOAT,&fmt);
        MUST(fmt.bufferFeatures&VK_FORMAT_FEATURE_ACCELERATION_STRUCTURE_VERTEX_BUFFER_BIT_KHR);
        chain();
        v.bufferDeviceAddress=v.descriptorIndexing=a.accelerationStructure=r.rayTracingPipeline=VK_TRUE;
        dc.pNext=&v;dc.enabledExtensionCount=3;dc.ppEnabledExtensionNames=names;
        return 0;
    }
};
template<class Observer>
int test_traversal(VkPhysicalDevice physical,VkDevice device,uint32_t family,Observer witness) {
    using Clock=std::chrono::steady_clock;
    auto ns=[](Clock::duration d){return (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();};
#define EXT(fn) auto fn=reinterpret_cast<PFN_##fn>(vkGetDeviceProcAddr(device,#fn));MUST(fn)
    EXT(vkGetAccelerationStructureBuildSizesKHR);
    EXT(vkCreateAccelerationStructureKHR);
    EXT(vkGetAccelerationStructureDeviceAddressKHR);
    EXT(vkCmdBuildAccelerationStructuresKHR);
    EXT(vkCreateRayTracingPipelinesKHR);
    EXT(vkGetRayTracingShaderGroupHandlesKHR);
    EXT(vkCmdTraceRaysKHR);
    EXT(vkDestroyAccelerationStructureKHR);
#undef EXT
    VkQueue queue{};vkGetDeviceQueue(device,family,0,&queue);MUST(queue);
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physical,&memory);
    struct Buffer {VkBuffer handle;VkDeviceMemory mem;void *map;VkDeviceAddress addr;};
    Buffer buffers[8]{};
    auto allocate=[&](Buffer& b,VkDeviceSize size,VkBufferUsageFlags usage)->int{
        MUST(!b.handle && size && size<=1024*1024);
        auto bi=init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        bi.size=size;
        bi.usage=usage|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        OK(vkCreateBuffer(device,&bi,nullptr,&b.handle));
        VkMemoryRequirements mr{};
        vkGetBufferMemoryRequirements(device,b.handle,&mr);
        auto ai=init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        auto af=init<VkMemoryAllocateFlagsInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO);af.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;ai.pNext=&af;ai.allocationSize=mr.size;
        MUST(mr.size>=bi.size && mr.size<=1024*1024);
        constexpr auto flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        unsigned j=0;
        for(;j<memory.memoryTypeCount;j++)
            if((mr.memoryTypeBits&(1u<<j)) && (memory.memoryTypes[j].propertyFlags&flags)==flags)break;
        MUST(j<memory.memoryTypeCount);
        ai.memoryTypeIndex=j;
        OK(vkAllocateMemory(device,&ai,nullptr,&b.mem));
        OK(vkBindBufferMemory(device,b.handle,b.mem,0));
        OK(vkMapMemory(device,b.mem,0,VK_WHOLE_SIZE,0,&b.map));
        auto address=init<VkBufferDeviceAddressInfo>(VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO);
        address.buffer=b.handle;b.addr=vkGetBufferDeviceAddress(device,&address);
        MUST(b.map && b.addr && b.addr%16==0 && b.addr<=UINT64_MAX-size);
        return 0;
    };
    // Non-indexed triangle pair in one BLAS. Row centers hit disjoint x ranges.
    constexpr float vertices[18]={
        -0.0625f,0,0, 0.9375f,0,0, -0.0625f,0.5f,0,
         0.4375f,0.5f,0, 1.4375f,0.5f,0, 0.4375f,1,0
    };
    constexpr auto input=VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    MUST(allocate(buffers[0],sizeof(vertices),input)==0);
    std::memcpy(buffers[0].map,vertices,sizeof(vertices));
    MUST(allocate(buffers[1],sizeof(VkAccelerationStructureInstanceKHR),input)==0);
    VkAccelerationStructureGeometryKHR geometry[2]{};
    auto& tri=geometry[0];tri.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    tri.geometryType=VK_GEOMETRY_TYPE_TRIANGLES_KHR;tri.flags=VK_GEOMETRY_OPAQUE_BIT_KHR;
    auto& t=tri.geometry.triangles;
    t.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
    t.vertexFormat=VK_FORMAT_R32G32B32_SFLOAT;t.vertexData.deviceAddress=buffers[0].addr;
    t.vertexStride=12;t.maxVertex=5;t.indexType=VK_INDEX_TYPE_NONE_KHR;
    auto& top=geometry[1];top.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    top.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR;
    top.geometry.instances=init<VkAccelerationStructureGeometryInstancesDataKHR>(VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR);
    top.geometry.instances.data.deviceAddress=buffers[1].addr;
    VkAccelerationStructureBuildGeometryInfoKHR builds[2]{};
    constexpr uint32_t counts[2]={2,1};
    for(unsigned i=0;i<2;i++){
        auto& build=builds[i];
        build.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
        build.type=i?VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR:VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        build.mode=VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        build.geometryCount=1;build.pGeometries=&geometry[i];
        auto size=init<VkAccelerationStructureBuildSizesInfoKHR>(VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR);
        vkGetAccelerationStructureBuildSizesKHR(device,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&build,&counts[i],&size);
        MUST(size.accelerationStructureSize && size.buildScratchSize<1024*1024-256);
        Buffer& storage=buffers[2+2*i];Buffer& scratch=buffers[3+2*i];
        MUST(allocate(storage,size.accelerationStructureSize,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR)==0);
        MUST(allocate(scratch,size.buildScratchSize+256,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)==0);
        build.scratchData.deviceAddress=(scratch.addr+255)&~VkDeviceAddress(255);
        auto ci=init<VkAccelerationStructureCreateInfoKHR>(VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR);
        ci.buffer=storage.handle;ci.size=size.accelerationStructureSize;ci.type=build.type;
        OK(vkCreateAccelerationStructureKHR(device,&ci,nullptr,&build.dstAccelerationStructure));
        auto ai=init<VkAccelerationStructureDeviceAddressInfoKHR>(VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR);
        ai.accelerationStructure=build.dstAccelerationStructure;
        const auto addr=vkGetAccelerationStructureDeviceAddressKHR(device,&ai);
        MUST(addr && addr%256==0);
        if(!i){
            VkAccelerationStructureInstanceKHR ins{};
            for(unsigned axis=0;axis<3;axis++)ins.transform.matrix[axis][axis]=1.0f;
            ins.mask=255;ins.accelerationStructureReference=addr;
            std::memcpy(buffers[1].map,&ins,sizeof(ins));
        }
    }
    constexpr auto gen=VK_SHADER_STAGE_RAYGEN_BIT_KHR;
    const VkDescriptorSetLayoutBinding bindings[]={
        {0,VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1,gen,nullptr},
        {1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,gen,nullptr}};
    auto sl=init<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    sl.bindingCount=2;sl.pBindings=bindings;
    VkDescriptorSetLayout set{};
    MUST(vkCreateDescriptorSetLayout(device,&sl,nullptr,&set)==VK_SUCCESS && set);
    auto pl=init<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    pl.setLayoutCount=1;pl.pSetLayouts=&set;
    VkPipelineLayout layout{};
    MUST(vkCreatePipelineLayout(device,&pl,nullptr,&layout)==VK_SUCCESS && layout);
    auto pc=init<VkPipelineCacheCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO);
    VkPipelineCache cache{};
    MUST(vkCreatePipelineCache(device,&pc,nullptr,&cache)==VK_SUCCESS && cache);
    VkPipelineShaderStageCreateInfo stages[3]{};
    VkRayTracingShaderGroupCreateInfoKHR groups[3]{};
    const uint32_t *code[]={code_rgen,code_rmiss,code_rchit};
    const size_t sizes[]={sizeof(code_rgen),sizeof(code_rmiss),sizeof(code_rchit)};
    constexpr VkShaderStageFlagBits bits[]={gen,VK_SHADER_STAGE_MISS_BIT_KHR,VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR};
    for(uint32_t i=0;i<3;i++){
        auto sm=init<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        sm.pCode=code[i];sm.codeSize=sizes[i];
        MUST(sm.codeSize>=20 && sm.pCode[0]==0x07230203);
        auto& stage=stages[i];
        stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stage.pName="main";stage.stage=bits[i];
        MUST(vkCreateShaderModule(device,&sm,nullptr,&stage.module)==VK_SUCCESS && stage.module);
        auto& group=groups[i];
        group.sType=VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR;
        group.type=i<2?VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR:VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR;
        group.anyHitShader=group.intersectionShader=VK_SHADER_UNUSED_KHR;
        group.generalShader=i<2?i:VK_SHADER_UNUSED_KHR;
        group.closestHitShader=i==2?i:VK_SHADER_UNUSED_KHR;
    }
    auto info=init<VkRayTracingPipelineCreateInfoKHR>(VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR);
    info.stageCount=3;info.pStages=stages;
    info.groupCount=3;info.pGroups=groups;
    info.layout=layout;info.maxPipelineRayRecursionDepth=1;info.basePipelineIndex=-1;
    VkPipeline pipeline{};
    OK(vkCreateRayTracingPipelinesKHR(device,VK_NULL_HANDLE,cache,1,&info,nullptr,&pipeline));
    MUST(pipeline);
    uint32_t handles[26];std::memset(handles,0xa5,sizeof(handles));
    OK(vkGetRayTracingShaderGroupHandlesKHR(device,pipeline,0,3,96,handles+1));
    MUST(handles[0]==0xa5a5a5a5u && handles[25]==0xa5a5a5a5u);
    MUST(allocate(buffers[6],256,VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR)==0);
    auto& sbt=buffers[6];
    const auto base=(sbt.addr+63)&~VkDeviceAddress(63);
    std::memset(sbt.map,0,256);
    VkStridedDeviceAddressRegionKHR table[4]{};
    for(unsigned i=0;i<3;i++){
        auto words=handles+1+8*i;
        MUST(words[0]==(0x80000000u|(i+1)));
        for(unsigned j=1;j<8;j++)MUST(words[j]==0);
        std::memcpy(static_cast<uint8_t*>(sbt.map)+(base-sbt.addr)+64*i,words,32);
        table[i]={base+64*i,64,64};
    }
    constexpr unsigned words=192;
    MUST(allocate(buffers[7],words*4,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)==0);
    VkDescriptorPoolSize poolSizes[]={{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1}};
    auto dp=init<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
    dp.maxSets=1;dp.poolSizeCount=2;dp.pPoolSizes=poolSizes;
    VkDescriptorPool descriptors{};
    OK(vkCreateDescriptorPool(device,&dp,nullptr,&descriptors));
    auto da=init<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    da.descriptorPool=descriptors;da.descriptorSetCount=1;da.pSetLayouts=&set;
    VkDescriptorSet ds{};OK(vkAllocateDescriptorSets(device,&da,&ds));
    auto acc=init<VkWriteDescriptorSetAccelerationStructureKHR>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR);
    acc.accelerationStructureCount=1;acc.pAccelerationStructures=&builds[1].dstAccelerationStructure;
    VkDescriptorBufferInfo output{buffers[7].handle,256,256};
    VkWriteDescriptorSet writes[2]{};
    for(unsigned i=0;i<2;i++){
        writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet=ds;writes[i].dstBinding=i;writes[i].descriptorType=bindings[i].descriptorType;
        writes[i].descriptorCount=1;
    }
    writes[0].pNext=&acc;writes[1].pBufferInfo=&output;
    vkUpdateDescriptorSets(device,2,writes,0,nullptr);
    auto cp=init<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    cp.queueFamilyIndex=family;cp.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool{};
    OK(vkCreateCommandPool(device,&cp,nullptr,&pool));
    auto ca=init<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    ca.commandPool=pool;ca.commandBufferCount=1;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    VkCommandBuffer cmd{};
    OK(vkAllocateCommandBuffers(device,&ca,&cmd));
    auto fc=init<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    VkFence fence{};
    OK(vkCreateFence(device,&fc,nullptr,&fence));
    auto submit=init<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
    int fd=-1;
    if constexpr(!Observer::trace_only){
        fd=open("words.bin",O_WRONLY|O_NOFOLLOW|O_CREAT|O_EXCL|O_CLOEXEC,0600);
        MUST(fd>=0);
    }
    for(unsigned run=0;run<10;run++){
        const uint32_t sentinel=0x71980000u|run;
        std::array<uint32_t,words> result{};
        result.fill(sentinel);
        std::memcpy(buffers[7].map,result.data(),sizeof(result));
        if(run){
            if constexpr(!Observer::trace_only)OK(vkResetFences(device,1,&fence));
            OK(vkResetCommandBuffer(cmd,0));
        }
        const auto start=Clock::now();
        auto begin=init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        OK(vkBeginCommandBuffer(cmd,&begin));
        auto barrier=init<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
        if(!run){
            barrier.srcAccessMask=VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
            barrier.dstAccessMask=VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
            constexpr auto build=VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
            for(unsigned i=0;i<2;i++){
                VkAccelerationStructureBuildRangeInfoKHR range{};
                range.primitiveCount=counts[i];
                const auto* ptr=&range;
                vkCmdBuildAccelerationStructuresKHR(cmd,1,&builds[i],&ptr);
                vkCmdPipelineBarrier(cmd,build,i?VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR:build,
                                     0,1,&barrier,0,nullptr,0,nullptr);
            }
        }
        constexpr auto point=VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR;
        vkCmdBindPipeline(cmd,point,pipeline);
        vkCmdBindDescriptorSets(cmd,point,layout,0,1,&ds,0,nullptr);
        vkCmdTraceRaysKHR(cmd,&table[0],&table[1],&table[2],&table[3],64,1,1);
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_PIPELINE_STAGE_HOST_BIT,
                             0,1,&barrier,0,nullptr,0,nullptr);
        OK(vkEndCommandBuffer(cmd));
        if constexpr(Observer::trace_only){
            std::printf("RECORDED run=%u builds=%u rays=64 submitted=0\n",run,run?0u:2u);
        }else{
            const auto recorded=Clock::now();
            MUST(witness.observe(run+1,0));
            const auto launch=Clock::now();
            OK(vkQueueSubmit(queue,1,&submit,fence));
            OK(vkWaitForFences(device,1,&fence,VK_TRUE,3000000000ULL));
            const auto finished=Clock::now();
            MUST(witness.observe(run+1,1));
            std::memcpy(result.data(),buffers[7].map,sizeof(result));
            MUST(write(fd,result.data(),sizeof(result))==ssize_t(sizeof(result)));
            MUST(witness.observe(run+1,2));
            for(unsigned j=0;j<words;j++){
                uint32_t expected=sentinel;
                if(j>=64 && j<128){
                    const unsigned primitive=(j-64)/8%2;
                    const bool hit=(j%8)/4==primitive;
                    expected=hit ? (0x80000000u | primitive) : 0x44332211u;
                }
                if(result[j]!=expected){
                    std::fprintf(stderr,"MISMATCH run=%u word=%u got=%08x expected=%08x\n",run,j,result[j],expected);
                    return 5;
                }
            }
            std::printf("CASE %u rays=64 hits=32 misses=32 guards=128 begin_ns=%lld record_ns=%lld submit_ns=%lld end_ns=%lld submit_wait_ns=%lld fence=ok\n",
                        run,ns(start.time_since_epoch()),ns(recorded-start),ns(launch.time_since_epoch()),
                        ns(finished.time_since_epoch()),ns(finished-launch));
        }
    }
    if constexpr(!Observer::trace_only){
        MUST(witness.observe(10,3));
        MUST(close(fd)==0);
    }
    vkDestroyFence(device,fence,nullptr);
    vkDestroyCommandPool(device,pool,nullptr);
    vkDestroyPipeline(device,pipeline,nullptr);
    for(const auto& stage:stages)vkDestroyShaderModule(device,stage.module,nullptr);
    vkDestroyPipelineCache(device,cache,nullptr);
    vkDestroyPipelineLayout(device,layout,nullptr);
    vkDestroyDescriptorPool(device,descriptors,nullptr);
    vkDestroyDescriptorSetLayout(device,set,nullptr);
    vkDestroyAccelerationStructureKHR(device,builds[1].dstAccelerationStructure,nullptr);
    vkDestroyAccelerationStructureKHR(device,builds[0].dstAccelerationStructure,nullptr);
    for(auto &b:buffers){
        vkUnmapMemory(device,b.mem);
        vkDestroyBuffer(device,b.handle,nullptr);
        vkFreeMemory(device,b.mem,nullptr);
    }
    return 0;
}
