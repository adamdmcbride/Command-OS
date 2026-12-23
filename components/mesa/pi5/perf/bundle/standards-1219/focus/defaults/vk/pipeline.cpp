// SPDX-License-Identifier: MIT
// Isolated ARM64 Linux no-device gate regression. No queues are submitted.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <set>
#include <vector>
#include <iterator>
#define CHECK(x) do { if(!(x)){std::fprintf(stderr,"REFUSED line=%d check=%s\n",__LINE__,#x);return 2;} } while(0)
#define QUERY(name) auto name=reinterpret_cast<PFN_##name>(get(instance,#name)); CHECK(name)
template<class T> static T init(VkStructureType kind){
    T out{};
    out.sType=kind;
    return out;
}
static bool absent(const char* path){
    struct stat st{};
    return syscall(SYS_newfstatat,AT_FDCWD,path,&st,AT_SYMLINK_NOFOLLOW)==-1 && errno==ENOENT;
}
static bool same(const char *a,const char *b){
    struct stat x{},y{};
    return !stat(a,&x)&&!stat(b,&y)&&x.st_dev==y.st_dev&&x.st_ino==y.st_ino;
}
#include "rgen.h"
#include "rmiss.h"
#include "rchit.h"
int main(int argc,char** argv){
    CHECK(argc==4 && argv[1][0]=='/');
    CHECK(!std::strcmp(argv[2],"0")||!std::strcmp(argv[2],"1"));
    CHECK(!std::strcmp(argv[3],"0")||!std::strcmp(argv[3],"1"));
    const bool indexing=*argv[2]=='1',rt=*argv[3]=='1';
    CHECK(rt && indexing);
    CHECK(absent("/dev/dri"));
    for(int i=0;i<64;i++)CHECK(absent(("/dev/video"+std::to_string(i)).c_str()));
    const auto shim=std::getenv("LD_PRELOAD");
    CHECK(shim && *shim=='/' && !std::strpbrk(shim,": \t\n") &&
          !std::strcmp(std::strrchr(shim,'/')+1,"libv3d_noop_drm_shim.so") &&
          dlopen(shim,RTLD_NOW|RTLD_NOLOAD));
    for(auto key:{"VKT_GPU","V3DV_VIDEO","MESA_VK_VERSION_OVERRIDE","MESA_EXTENSION_OVERRIDE",
                  "V3DV_RT_NIR","V3DV_RT_SCHED","V3DV_RT_STATS","VK_INSTANCE_LAYERS","LD_AUDIT"})
        CHECK(!std::getenv(key));
    for(auto key:{"V3DV_DESCRIPTOR_INDEXING","V3DV_RT"}){
        const auto value=std::getenv(key);
        CHECK(!value || !std::strcmp(value,"0") || !std::strcmp(value,"1"));
        std::printf("ENV %s=%s\n",key,value?value:"unset");
    }
    void *icd=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);
    if(!icd){std::fprintf(stderr,"ICD %s\n",dlerror());return 3;}
    auto sym=dlsym(icd,"vk_icdGetInstanceProcAddr");
    Dl_info meta{};
    CHECK(sym && dladdr(sym,&meta) && same(argv[1],meta.dli_fname));
    auto get=reinterpret_cast<PFN_vkGetInstanceProcAddr>(sym);
    using Negotiate=VkResult(*)(uint32_t*);
    auto negotiate=reinterpret_cast<Negotiate>(dlsym(icd,"vk_icdNegotiateLoaderICDInterfaceVersion"));
    uint32_t version=5;
    CHECK(negotiate && negotiate(&version)==VK_SUCCESS && version==5);
    VkInstance instance{};
    QUERY(vkCreateInstance);
    auto app=init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.pApplicationName="command-vk14-gates";
    app.apiVersion=VK_API_VERSION_1_4;
    auto ci=init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    ci.pApplicationInfo=&app;
    CHECK(vkCreateInstance(&ci,nullptr,&instance)==VK_SUCCESS);
    QUERY(vkDestroyInstance);
    QUERY(vkEnumeratePhysicalDevices);
    QUERY(vkGetPhysicalDeviceProperties2);
    QUERY(vkGetPhysicalDeviceFeatures2);
    QUERY(vkEnumerateDeviceExtensionProperties);
    QUERY(vkGetPhysicalDeviceQueueFamilyProperties);
    QUERY(vkCreateDevice);
    QUERY(vkGetDeviceProcAddr);
    QUERY(vkDestroyDevice);
    uint32_t n=1;
    VkPhysicalDevice pd{};
    CHECK(vkEnumeratePhysicalDevices(instance,&n,&pd)==VK_SUCCESS && n==1 && pd);
    n=0;
    CHECK(vkEnumerateDeviceExtensionProperties(pd,nullptr,&n,nullptr)==VK_SUCCESS && n && n<1024);
    std::vector<VkExtensionProperties> list(n);
    CHECK(vkEnumerateDeviceExtensionProperties(pd,nullptr,&n,list.data())==VK_SUCCESS && n==list.size());
    std::set<std::string> extensions;
    for(const auto& e:list)CHECK(extensions.emplace(e.extensionName).second);
    auto has=[&](const char *s){return extensions.count(s)!=0;};
    const char *ray[]={"VK_KHR_acceleration_structure","VK_KHR_deferred_host_operations",
                       "VK_KHR_ray_query","VK_KHR_ray_tracing_pipeline",
                       "VK_KHR_ray_tracing_maintenance1","VK_KHR_pipeline_library"};
    for(const auto& e:extensions)std::printf("EXT %s\n",e.c_str());
    CHECK(has("VK_EXT_descriptor_indexing")==indexing);
    for(auto s:ray)CHECK(has(s)==rt);
    CHECK(!has("VK_EXT_external_memory_host"));
    CHECK(!has("VK_KHR_video_queue") && !has("VK_KHR_video_decode_queue") && !has("VK_KHR_video_decode_h265"));
    auto prop=init<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
    auto asprop=init<VkPhysicalDeviceAccelerationStructurePropertiesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR);
    auto rtprop=init<VkPhysicalDeviceRayTracingPipelinePropertiesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR);
    if(rt){prop.pNext=&asprop;asprop.pNext=&rtprop;}
    vkGetPhysicalDeviceProperties2(pd,&prop);
    const auto& p=prop.properties;
    CHECK(!std::strcmp(p.deviceName,"V3D 7.1.10.2") && p.vendorID==0x14e4 && p.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU);
    CHECK(p.apiVersion==VK_MAKE_API_VERSION(0,1,4,370));
    std::printf("DEVICE %s api=1.4.370 driver=%u extensions=%u max_ssbo=%u max_sampled=%u\n",
                p.deviceName,p.driverVersion,n,p.limits.maxPerStageDescriptorStorageBuffers,p.limits.maxPerStageDescriptorSampledImages);
    if(rt){
        CHECK(asprop.maxPrimitiveCount>=((1u<<29)-1) && rtprop.maxRayRecursionDepth==31 && rtprop.shaderGroupHandleSize==32);
        std::printf("RAY primitives=%llu recursion=%u\n",static_cast<unsigned long long>(asprop.maxPrimitiveCount),rtprop.maxRayRecursionDepth);
    }
    auto f=init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    auto d=init<VkPhysicalDeviceVulkan12Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES);
    auto v=init<VkPhysicalDeviceVulkan14Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES);
    auto a=init<VkPhysicalDeviceAccelerationStructureFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR);
    auto r=init<VkPhysicalDeviceRayTracingPipelineFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR);
    auto q=init<VkPhysicalDeviceRayQueryFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR);
    auto m=init<VkPhysicalDeviceRayTracingMaintenance1FeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_MAINTENANCE_1_FEATURES_KHR);
    f.pNext=&d;d.pNext=&v;
    if(rt){v.pNext=&a;a.pNext=&r;r.pNext=&q;q.pNext=&m;}
    vkGetPhysicalDeviceFeatures2(pd,&f);
    CHECK(d.descriptorIndexing==indexing && d.runtimeDescriptorArray==indexing &&
          d.descriptorBindingPartiallyBound==indexing && d.shaderUniformTexelBufferArrayNonUniformIndexing==indexing);
    CHECK(d.shaderUniformTexelBufferArrayDynamicIndexing && d.shaderStorageTexelBufferArrayDynamicIndexing && d.bufferDeviceAddress);
    if(rt)CHECK(a.accelerationStructure && q.rayQuery && r.rayTracingPipeline &&
                r.rayTracingPipelineShaderGroupHandleCaptureReplay && m.rayTracingMaintenance1);
    // The 13 direct Vulkan14 fields in the project's LunarG minimum profile.
    CHECK(v.globalPriorityQuery && v.shaderSubgroupRotate && v.shaderSubgroupRotateClustered &&
          v.shaderFloatControls2 && v.shaderExpectAssume && v.bresenhamLines &&
          v.vertexAttributeInstanceRateDivisor && v.indexTypeUint8 && v.dynamicRenderingLocalRead &&
          v.maintenance5 && v.maintenance6 && v.pushDescriptor && v.pipelineRobustness);
    std::printf("FEATURES minimum14=13 host_image_copy=%u protected=%u tess=%u stats=%u int64=%u fp64=%u\n",
                v.hostImageCopy,v.pipelineProtectedAccess,f.features.tessellationShader,
                f.features.pipelineStatisticsQuery,f.features.shaderInt64,f.features.shaderFloat64);
    // Enable only the intended subset. Do not enable every reported capability.
    d=init<VkPhysicalDeviceVulkan12Features>(d.sType);d.pNext=&v;
    d.descriptorIndexing=indexing;d.runtimeDescriptorArray=indexing;
    d.descriptorBindingPartiallyBound=indexing;d.shaderUniformTexelBufferArrayNonUniformIndexing=indexing;
    d.shaderUniformTexelBufferArrayDynamicIndexing=VK_TRUE;
    d.shaderStorageTexelBufferArrayDynamicIndexing=VK_TRUE;
    d.bufferDeviceAddress=VK_TRUE;
    v=init<VkPhysicalDeviceVulkan14Features>(v.sType);
    v.maintenance5=v.maintenance6=v.pushDescriptor=VK_TRUE;
    if(rt){
        a=init<VkPhysicalDeviceAccelerationStructureFeaturesKHR>(a.sType);
        r=init<VkPhysicalDeviceRayTracingPipelineFeaturesKHR>(r.sType);
        q=init<VkPhysicalDeviceRayQueryFeaturesKHR>(q.sType);
        m=init<VkPhysicalDeviceRayTracingMaintenance1FeaturesKHR>(m.sType);
        v.pNext=&a;a.pNext=&r;r.pNext=&q;q.pNext=&m;
        a.accelerationStructure=q.rayQuery=r.rayTracingPipeline=m.rayTracingMaintenance1=VK_TRUE;
    }
    n=0;vkGetPhysicalDeviceQueueFamilyProperties(pd,&n,nullptr);
    CHECK(n>0 && n<32);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(pd,&n,families.data());
    CHECK(n==families.size() && (families.front().queueFlags&VK_QUEUE_COMPUTE_BIT));
    auto queue=init<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    float priority=0.5f;
    queue.queueCount=1;queue.pQueuePriorities=&priority;
    auto dc=init<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    dc.pNext=&d;dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&queue;
    if(rt){dc.enabledExtensionCount=std::size(ray);dc.ppEnabledExtensionNames=ray;}
    VkDevice device{};
    CHECK(vkCreateDevice(pd,&dc,nullptr,&device)==VK_SUCCESS && device);
    if(rt)for(auto name:{"vkCreateAccelerationStructureKHR","vkCmdBuildAccelerationStructuresKHR",
                         "vkCreateRayTracingPipelinesKHR","vkCmdTraceRaysKHR","vkCreateDeferredOperationKHR"})
        CHECK(vkGetDeviceProcAddr(device,name)!=nullptr);
    // The offline test creates pipelines only. No acceleration structures,
    // command buffers, submission or surface are needed.
#define DEVICE(name) auto name=reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device,#name)); CHECK(name)
    DEVICE(vkCreateShaderModule);
    DEVICE(vkDestroyShaderModule);
    DEVICE(vkCreateDescriptorSetLayout);
    DEVICE(vkDestroyDescriptorSetLayout);
    DEVICE(vkCreatePipelineLayout);
    DEVICE(vkDestroyPipelineLayout);
    DEVICE(vkCreatePipelineCache);
    DEVICE(vkDestroyPipelineCache);
    DEVICE(vkCreateRayTracingPipelinesKHR);
    DEVICE(vkGetRayTracingShaderGroupHandlesKHR);
    DEVICE(vkDestroyPipeline);
#undef DEVICE
    constexpr auto gen=VK_SHADER_STAGE_RAYGEN_BIT_KHR;
    const VkDescriptorSetLayoutBinding bindings[]={
        {0,VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1,gen,nullptr},
        {1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,gen,nullptr}};
    auto sl=init<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    sl.bindingCount=2;sl.pBindings=bindings;
    VkDescriptorSetLayout set{};
    CHECK(vkCreateDescriptorSetLayout(device,&sl,nullptr,&set)==VK_SUCCESS && set);
    auto pl=init<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    pl.setLayoutCount=1;pl.pSetLayouts=&set;
    VkPipelineLayout layout{};
    CHECK(vkCreatePipelineLayout(device,&pl,nullptr,&layout)==VK_SUCCESS && layout);
    auto pc=init<VkPipelineCacheCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO);
    VkPipelineCache cache{};
    CHECK(vkCreatePipelineCache(device,&pc,nullptr,&cache)==VK_SUCCESS && cache);
    VkPipelineShaderStageCreateInfo stages[3]{};
    VkRayTracingShaderGroupCreateInfoKHR groups[3]{};
    const uint32_t *code[]={code_rgen,code_rmiss,code_rchit};
    const size_t sizes[]={sizeof(code_rgen),sizeof(code_rmiss),sizeof(code_rchit)};
    constexpr VkShaderStageFlagBits bits[]={gen,VK_SHADER_STAGE_MISS_BIT_KHR,VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR};
    for(uint32_t i=0;i<3;i++){
        auto sm=init<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        sm.pCode=code[i];sm.codeSize=sizes[i];
        CHECK(sm.codeSize>=20 && sm.pCode[0]==0x07230203);
        auto& stage=stages[i];
        stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stage.pName="main";stage.stage=bits[i];
        CHECK(vkCreateShaderModule(device,&sm,nullptr,&stage.module)==VK_SUCCESS && stage.module);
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
    for(unsigned pass=0;pass<2;pass++){
        VkPipelineCreationFeedback fb{};
        auto create=init<VkPipelineCreationFeedbackCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO);
        create.pPipelineCreationFeedback=&fb;
        info.pNext=&create;
        VkPipeline pipeline{};
        const VkResult result=vkCreateRayTracingPipelinesKHR(device,VK_NULL_HANDLE,cache,1,&info,nullptr,&pipeline);
        const bool hit=(fb.flags&VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT)!=0;
        std::printf("RT_CREATE pass=%u rc=%d valid=%u cache_hit=%u\n",pass,int(result),
                    unsigned((fb.flags&VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT)!=0),unsigned(hit));
        CHECK(result==VK_SUCCESS && pipeline);
        CHECK((fb.flags&VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT) && hit==(pass==1));
        // V3DV 0072 assigns LOCAL_HANDLE | (index+1) to non-library groups.
        // The remaining bytes are zeroed by GetRayTracingShaderGroupHandles.
        uint32_t handles[26];
        std::memset(handles,0xa5,sizeof(handles));
        CHECK(vkGetRayTracingShaderGroupHandlesKHR(device,pipeline,0,3,96,handles+1)==VK_SUCCESS);
        CHECK(handles[0]==0xa5a5a5a5u && handles[25]==0xa5a5a5a5u);
        for(unsigned i=0;i<3;i++){
            const auto *words=handles+1+8*i;
            CHECK(words[0]==(0x80000000u|(i+1)));
            for(unsigned j=1;j<8;j++)CHECK(words[j]==0);
            uint32_t single[8];
            std::memset(single,0x5a,sizeof(single));
            CHECK(vkGetRayTracingShaderGroupHandlesKHR(device,pipeline,i,1,sizeof(single),single)==VK_SUCCESS);
            CHECK(std::memcmp(words,single,sizeof(single))==0);
        }
        std::printf("RT_HANDLES pass=%u ids=%08x,%08x,%08x individual=3 guards=2\n",
                    pass,handles[1],handles[9],handles[17]);
        vkDestroyPipeline(device,pipeline,nullptr);
    }
    for(const auto& stage:stages)vkDestroyShaderModule(device,stage.module,nullptr);
    vkDestroyPipelineCache(device,cache,nullptr);
    vkDestroyPipelineLayout(device,layout,nullptr);
    vkDestroyDescriptorSetLayout(device,set,nullptr);
    vkDestroyDevice(device,nullptr);
    vkDestroyInstance(instance,nullptr);
    std::puts("RT_PIPELINE_OK creates=2 groups=3 hit=1 submitted=0");
}
