// SPDX-License-Identifier: MIT
// Build-only V3DV comparison. No rendering, queues, presentation or native display.
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <string>
#include <fstream>
#include <unistd.h>
#define CHECK(test) do { if (!(test)) { std::fprintf(stderr,"REFUSED %d %s\n",__LINE__,#test); std::exit(2); } } while(0)
#define OK(test) CHECK((test)==VK_SUCCESS)
template<class T> T info(VkStructureType type) { T t{}; t.sType=type; return t; }
static VkShaderModule load(VkDevice d,const char *name) {
    std::ifstream in(name,std::ios::binary|std::ios::ate);
    CHECK(in);
    long n=in.tellg();
    CHECK(n>20 && n%4==0 && n<131072);
    std::vector<uint32_t> w(n/4);
    CHECK(in.seekg(0).read(reinterpret_cast<char*>(w.data()),n) && w[0]==0x07230203);
    auto m=info<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    m.pCode=w.data();m.codeSize=n;
    VkShaderModule out{};
    OK(vkCreateShaderModule(d,&m,nullptr,&out));
    return out;
}
int main(){
    const char* shim=std::getenv("LD_PRELOAD");
    CHECK(shim && std::strstr(shim,"/libv3d_noop_drm_shim.so"));
    auto app=info<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.apiVersion=VK_API_VERSION_1_3;
    auto ci=info<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    ci.pApplicationInfo=&app;
    VkInstance instance{};
    OK(vkCreateInstance(&ci,nullptr,&instance));
    uint32_t count=1;
    VkPhysicalDevice phys{};
    OK(vkEnumeratePhysicalDevices(instance,&count,&phys));
    CHECK(count==1);
    VkPhysicalDeviceProperties prop{};
    vkGetPhysicalDeviceProperties(phys,&prop);
    CHECK(!std::strcmp(prop.deviceName,"V3D 7.1.10.2"));
    const float priority=1.f;
    auto q=info<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    q.queueCount=1;q.pQueuePriorities=&priority;
    auto exe=info<VkPhysicalDevicePipelineExecutablePropertiesFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR);
    exe.pipelineExecutableInfo=true;
    auto dr=info<VkPhysicalDeviceDynamicRenderingFeatures>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES);
    dr.dynamicRendering=true;dr.pNext=&exe;
    VkPhysicalDeviceFeatures f{};f.vertexPipelineStoresAndAtomics=true;
    const char *ext=VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME;
    auto dev=info<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    dev.pNext=&dr;dev.pEnabledFeatures=&f;dev.pQueueCreateInfos=&q;dev.queueCreateInfoCount=1;
    dev.enabledExtensionCount=1;dev.ppEnabledExtensionNames=&ext;
    VkDevice d{};
    OK(vkCreateDevice(phys,&dev,nullptr,&d));
    auto properties=reinterpret_cast<PFN_vkGetPipelineExecutablePropertiesKHR>(vkGetDeviceProcAddr(d,"vkGetPipelineExecutablePropertiesKHR"));
    auto representations=reinterpret_cast<PFN_vkGetPipelineExecutableInternalRepresentationsKHR>(vkGetDeviceProcAddr(d,"vkGetPipelineExecutableInternalRepresentationsKHR"));
    CHECK(properties && representations);
    auto sl=info<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    VkDescriptorSetLayoutBinding b{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT,nullptr};
    sl.bindingCount=1;sl.pBindings=&b;
    VkDescriptorSetLayout set{};
    OK(vkCreateDescriptorSetLayout(d,&sl,nullptr,&set));
    auto pl=info<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    pl.setLayoutCount=1;pl.pSetLayouts=&set;
    VkPipelineLayout layout{};
    OK(vkCreatePipelineLayout(d,&pl,nullptr,&layout));
    auto vs=info<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
    vs.module=load(d,"atomic.spv");vs.pName="main";vs.stage=VK_SHADER_STAGE_VERTEX_BIT;
    auto fs=vs;fs.module=load(d,"empty.spv");fs.stage=VK_SHADER_STAGE_FRAGMENT_BIT;
    VkPipelineShaderStageCreateInfo stages[]={vs,fs};
    auto vi=info<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
    auto ia=info<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
    ia.topology=VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    VkViewport viewport{0,0,8,8,0,1};
    VkRect2D rect{{0,0},{8,8}};
    auto vp=info<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
    vp.viewportCount=vp.scissorCount=1;vp.pViewports=&viewport;vp.pScissors=&rect;
    auto rs=info<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
    rs.lineWidth=1.f;rs.polygonMode=VK_POLYGON_MODE_FILL;
    auto ms=info<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
    ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    auto cb=info<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
    auto rendering=info<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
    auto pipeline=info<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
    pipeline.pNext=&rendering;
    pipeline.flags=VK_PIPELINE_CREATE_CAPTURE_INTERNAL_REPRESENTATIONS_BIT_KHR;
    pipeline.pVertexInputState=&vi;pipeline.pInputAssemblyState=&ia;pipeline.pViewportState=&vp;
    pipeline.pRasterizationState=&rs;pipeline.pMultisampleState=&ms;pipeline.pColorBlendState=&cb;
    pipeline.layout=layout;pipeline.pStages=stages;
    for(int mode: {0,1,2,0}){
        rs.rasterizerDiscardEnable=mode!=0;
        pipeline.stageCount=mode==2?1:2;
        VkPipeline pipe{};
        OK(vkCreateGraphicsPipelines(d,VK_NULL_HANDLE,1,&pipeline,nullptr,&pipe));
        auto pi=info<VkPipelineInfoKHR>(VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR);
        pi.pipeline=pipe;
        uint32_t n=0;
        OK(properties(d,&pi,&n,nullptr));CHECK(n>=2 && n<20);
        std::vector<VkPipelineExecutablePropertiesKHR> props(n,info<VkPipelineExecutablePropertiesKHR>(VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_PROPERTIES_KHR));
        OK(properties(d,&pi,&n,props.data()));
        uint32_t found=0;
        for(unsigned i=0;i<n;i++){
            if(props[i].stages!=VK_SHADER_STAGE_VERTEX_BIT)continue;
            auto e=info<VkPipelineExecutableInfoKHR>(VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR);
            e.pipeline=pipe;e.executableIndex=i;
            uint32_t m=0;
            OK(representations(d,&e,&m,nullptr)); CHECK(m && m<=3);
            std::vector<VkPipelineExecutableInternalRepresentationKHR> ir(m,info<VkPipelineExecutableInternalRepresentationKHR>(VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INTERNAL_REPRESENTATION_KHR));
            OK(representations(d,&e,&m,ir.data()));
            std::vector<std::vector<char>> data(m);
            for(unsigned j=0;j<m;j++){
                CHECK(ir[j].dataSize<1024*1024);
                data[j].resize(ir[j].dataSize+1);ir[j].pData=data[j].data();
            }
            OK(representations(d,&e,&m,ir.data()));
            for(auto &r:ir) if(!std::strncmp(r.name,"QPU",3)){
                CHECK(r.isText && r.dataSize);
                std::printf("BEGIN %d %s\n%s\nEND\n",mode,props[i].name,static_cast<const char*>(r.pData));
                ++found;
            }
        }
        CHECK(found==2);
        vkDestroyPipeline(d,pipe,nullptr);
    }
    vkDestroyShaderModule(d,vs.module,nullptr);vkDestroyShaderModule(d,fs.module,nullptr);
    vkDestroyPipelineLayout(d,layout,nullptr);vkDestroyDescriptorSetLayout(d,set,nullptr);
    vkDestroyDevice(d,nullptr);vkDestroyInstance(instance,nullptr);
    std::puts("CONTROL_PASS");
}

