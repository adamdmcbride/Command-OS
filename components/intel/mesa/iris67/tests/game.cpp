#include <vulkan/vulkan.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <vector>
using namespace std;
using Clock=chrono::steady_clock;
static void check(bool ok,const char* msg){if(!ok)throw runtime_error(msg);}
#define VK(x) check((x)==VK_SUCCESS,#x)
#include <fstream>
#include <cmath>
#include <cstdint>
// Minimal Vulkan 1.2 workload shared by stock and the development driver.
static constexpr uint32_t W=256, H=256, N=W*H;
static VkShaderModule module(VkDevice d,const char *path){
    ifstream f(path,ios::binary|ios::ate);
    auto n=f.tellg();check(n>0 && n%4==0,"shader length");
    vector<uint32_t> spv(n/4);f.seekg(0);check(bool(f.read((char*)spv.data(),n)),"shader read");
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize=n;ci.pCode=spv.data();
    VkShaderModule s{};VK(vkCreateShaderModule(d,&ci,nullptr,&s));return s;
}
int main(int argc, char **argv)try{
    const bool general = argc == 2 && !strcmp(argv[1], "--general");
    const bool compareLayouts = general || (argc == 2 && !strcmp(argv[1], "--optimal"));
    check(argc == 1 || compareLayouts, "usage: game [--general|--optimal]");
    for(const char* key:{"MESA_VK_VERSION_OVERRIDE","VK_INSTANCE_LAYERS","LD_PRELOAD"})check(!getenv(key),"Unexpected override");
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ic.pApplicationInfo=&app;
    VkInstance instance{};VK(vkCreateInstance(&ic,nullptr,&instance));
    uint32_t n=0;VK(vkEnumeratePhysicalDevices(instance,&n,nullptr));check(n==1,"Select one device");
    VkPhysicalDevice gpu{};VK(vkEnumeratePhysicalDevices(instance,&n,&gpu));
    VkPhysicalDeviceProperties p{};vkGetPhysicalDeviceProperties(gpu,&p);
    check(p.vendorID==0x8086&&p.deviceID==0x0a2e,"Requires Iris 5100");
    printf("Iris 5100 %u.%u.%u cacheUUID=",VK_API_VERSION_MAJOR(p.apiVersion),VK_API_VERSION_MINOR(p.apiVersion),VK_API_VERSION_PATCH(p.apiVersion));
    for(auto x:p.pipelineCacheUUID)printf("%02x",x);
    puts("");
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,nullptr);
    vector<VkQueueFamilyProperties> props(n);vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,props.data());
    uint32_t family=0;while(family<n&&!(props[family].queueFlags&VK_QUEUE_GRAPHICS_BIT))++family;
    check(family<n,"Missing queue");
    float priority=1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;
    const char *extensions[]={VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME,
                              VK_EXT_GRAPHICS_PIPELINE_LIBRARY_EXTENSION_NAME,
                              VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME};
    VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT};
    features.graphicsPipelineLibrary=VK_TRUE;
    di.pNext=&features;di.enabledExtensionCount=2;di.ppEnabledExtensionNames=extensions;
    VkPhysicalDeviceUnifiedImageLayoutsFeaturesKHR unified{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFIED_IMAGE_LAYOUTS_FEATURES_KHR};
    if (compareLayouts) {
        unified.unifiedImageLayouts = VK_TRUE;
        features.pNext = &unified;
        di.enabledExtensionCount = 3;
        puts(general ? "layouts GENERAL" : "layouts OPTIMAL");
    }
    VkDevice d{};VK(vkCreateDevice(gpu,&di,nullptr,&d));
    VkQueue q{};vkGetDeviceQueue(d,family,0,&q);
    VkPhysicalDeviceMemoryProperties types{};vkGetPhysicalDeviceMemoryProperties(gpu,&types);
    auto allocate=[&](VkMemoryRequirements req,VkMemoryPropertyFlags flags) {
        uint32_t t=0;
        while(t<types.memoryTypeCount && (!(req.memoryTypeBits&(1u<<t)) ||
            (types.memoryTypes[t].propertyFlags&flags)!=flags)) ++t;
        check(t<types.memoryTypeCount,"memory type");
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize=req.size;ai.memoryTypeIndex=t;
        VkDeviceMemory mem{};VK(vkAllocateMemory(d,&ai,nullptr,&mem));return mem;
    };
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size=N*8;bi.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer b{};VK(vkCreateBuffer(d,&bi,nullptr,&b));
    VkMemoryRequirements req{};vkGetBufferMemoryRequirements(d,b,&req);
    auto bm=allocate(req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkBindBufferMemory(d,b,bm,0));void* ptr{};VK(vkMapMemory(d,bm,0,N*8,0,&ptr));
    VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    im.imageType=VK_IMAGE_TYPE_2D; im.format=VK_FORMAT_R8G8B8A8_UNORM; im.extent={W,H,1};
    im.mipLevels=im.arrayLayers=1;im.samples=VK_SAMPLE_COUNT_1_BIT;
    im.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    VkImage image{};VK(vkCreateImage(d,&im,nullptr,&image));
    vkGetImageMemoryRequirements(d,image,&req);auto mem=allocate(req,0);
    VK(vkBindImageMemory(d,image,mem,0));
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image=image;view.format=im.format;view.viewType=VK_IMAGE_VIEW_TYPE_2D;
    view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    VkImageView iv{};VK(vkCreateImageView(d,&view,nullptr,&iv));
    VkAttachmentDescription a{};a.format=im.format;a.samples=im.samples;
    a.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;a.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;a.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.finalLayout=general ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    VkAttachmentReference ref{0,general ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};sub.colorAttachmentCount=1;sub.pColorAttachments=&ref;
    VkSubpassDependency dep{0,VK_SUBPASS_EXTERNAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,0};
    VkRenderPassCreateInfo ri{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ri.attachmentCount=1;ri.pAttachments=&a;ri.subpassCount=1;ri.pSubpasses=&sub;
    ri.dependencyCount=1;ri.pDependencies=&dep;
    VkRenderPass rp{};VK(vkCreateRenderPass(d,&ri,nullptr,&rp));
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass=rp;fi.attachmentCount=1;fi.pAttachments=&iv;fi.width=W;fi.height=H;fi.layers=1;
    VkFramebuffer fb{};VK(vkCreateFramebuffer(d,&fi,nullptr,&fb));
    VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT,0,4};
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.pushConstantRangeCount=1;li.pPushConstantRanges=&range;
    VkPipelineLayout layout{};VK(vkCreatePipelineLayout(d,&li,nullptr,&layout));
    VkPipelineShaderStageCreateInfo stages[2]{};
    for(int i:{0,1}){
        auto& s=stages[i];s.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        s.stage=i?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT;
        s.module=module(d,i?"frag.spv":"vert.spv");s.pName="main";
    }
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport vp{0,0,W,H,0,1};VkRect2D sc{{0,0},{W,H}};
    VkPipelineViewportStateCreateInfo vs{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vs.viewportCount=vs.scissorCount=1;vs.pViewports=&vp;vs.pScissors=&sc;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.lineWidth=1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples=im.samples;
    VkPipelineColorBlendAttachmentState att{};att.colorWriteMask=15;
    VkPipelineColorBlendStateCreateInfo cs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cs.attachmentCount=1;cs.pAttachments=&att;
    VkGraphicsPipelineCreateInfo gi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gi.stageCount=2;gi.pStages=stages;gi.pVertexInputState=&vi;gi.pInputAssemblyState=&ia;
    gi.pViewportState=&vs;gi.pRasterizationState=&rs;gi.pMultisampleState=&ms;
    gi.pColorBlendState=&cs;gi.layout=layout;gi.renderPass=rp;
    VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    VkPipelineCache cache{};
    const auto begin=Clock::now();
    VK(vkCreatePipelineCache(d,&ci,nullptr,&cache));
    VkPipeline leaf[4]{}, group[2]{};
    constexpr auto flags=VK_PIPELINE_CREATE_LIBRARY_BIT_KHR|VK_PIPELINE_CREATE_RETAIN_LINK_TIME_OPTIMIZATION_INFO_BIT_EXT;
    for(int i=0;i<4;++i){
        VkGraphicsPipelineLibraryCreateInfoEXT lib{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT};
        lib.flags=1u<<i;
        VkGraphicsPipelineCreateInfo part{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        part.pNext=&lib;part.flags=flags;
        if(i==0){part.pVertexInputState=&vi;part.pInputAssemblyState=&ia;}
        if(i==1){part.pViewportState=&vs;part.pRasterizationState=&rs;}
        if(i==1||i==2){part.layout=layout;part.stageCount=1;part.pStages=stages+(i-1);}
        if(i>=1)part.renderPass=rp;
        if(i>=2)part.pMultisampleState=&ms;
        if(i==3)part.pColorBlendState=&cs;
        VK(vkCreateGraphicsPipelines(d,cache,1,&part,nullptr,leaf+i));
    }
    for(auto s:stages)vkDestroyShaderModule(d,s.module,nullptr);
    VkPipelineLibraryCreateInfoKHR links{VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR};
    links.libraryCount=2;
    gi={VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gi.layout=layout;gi.renderPass=rp;gi.pNext=&links;gi.flags=flags;
    for(int i=0;i<2;++i){
        links.pLibraries=leaf+2*i;
        VK(vkCreateGraphicsPipelines(d,cache,1,&gi,nullptr,group+(1-i)));
    }
    for(auto p:leaf)vkDestroyPipeline(d,p,nullptr);
    links.pLibraries=group;gi.flags=0;
    VkPipeline pipe{};VK(vkCreateGraphicsPipelines(d,cache,1,&gi,nullptr,&pipe));
    const auto compiled=Clock::now();
    size_t size=0;
    VK(vkGetPipelineCacheData(d,cache,&size,nullptr));
    check(size>sizeof(VkPipelineCacheHeaderVersionOne)&&size<1024*1024,"cache payload");
    vector<uint8_t> data(size);
    VK(vkGetPipelineCacheData(d,cache,&size,data.data()));
    VkPipelineCacheHeaderVersionOne header{};
    memcpy(&header,data.data(),sizeof(header));
    check(header.headerSize==sizeof(header)&&header.headerVersion==VK_PIPELINE_CACHE_HEADER_VERSION_ONE&&
          header.vendorID==p.vendorID&&header.deviceID==p.deviceID&&
          memcmp(header.pipelineCacheUUID,p.pipelineCacheUUID,VK_UUID_SIZE)==0,"cache identity");
    vkDestroyPipeline(d,pipe,nullptr);
    vkDestroyPipelineCache(d,cache,nullptr);
    ci.initialDataSize=size;ci.pInitialData=data.data();
    gi.flags=VK_PIPELINE_CREATE_LINK_TIME_OPTIMIZATION_BIT_EXT;
    const auto seed=Clock::now();
    VK(vkCreatePipelineCache(d,&ci,nullptr,&cache));
    VK(vkCreateGraphicsPipelines(d,cache,1,&gi,nullptr,&pipe));
    for(auto p:group)vkDestroyPipeline(d,p,nullptr);
    const auto ready=Clock::now();
    vkDestroyPipelineCache(d,cache,nullptr);
    printf("pipeline_us %.3f replay_us %.3f cache_bytes %zu\n",
        chrono::duration<double,micro>(compiled-begin).count(),
        chrono::duration<double,micro>(ready-seed).count(),size);
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.queueFamilyIndex=family;pci.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool{};VK(vkCreateCommandPool(d,&pci,nullptr,&pool));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool=pool;ca.commandBufferCount=1;VkCommandBuffer cmd{};
    VK(vkAllocateCommandBuffers(d,&ca,&cmd));
    VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence{};VK(vkCreateFence(d,&fc,nullptr,&fence));
    uint64_t hash=14695981039346656037ull;
    unsigned borderline=0;
    vector<double> times;
    for(unsigned frame=0;frame<200;++frame){
        float cutoff=float(frame%5)*0.25f;
        VK(vkResetCommandBuffer(cmd,0));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(cmd,&begin));
        auto fills=[&](unsigned first){
            for(unsigned i=first;i<first+32;++i)
                vkCmdFillBuffer(cmd,b,(N+i*1024)*4,4096,0x12340000u+frame*64+i);
        };
        fills(0);
        VkRenderPassBeginInfo start{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        VkClearValue clear{};start.renderPass=rp;start.framebuffer=fb;start.renderArea=sc;
        start.clearValueCount=1;start.pClearValues=&clear;
        vkCmdBeginRenderPass(cmd,&start,VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipe);
        vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_FRAGMENT_BIT,0,4,&cutoff);
        vkCmdDraw(cmd,3,1,0,0);vkCmdEndRenderPass(cmd);
        fills(32);
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        copy.imageExtent=im.extent;
        vkCmdCopyImageToBuffer(cmd,image,a.finalLayout,b,1,&copy);
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;mb.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,nullptr,0,nullptr);
        VK(vkEndCommandBuffer(cmd));VK(vkResetFences(d,1,&fence));
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;
        auto t=Clock::now();VK(vkQueueSubmit(q,1,&si,fence));VK(vkWaitForFences(d,1,&fence,VK_TRUE,3000000000ull));
        if(frame>=20)times.push_back(chrono::duration<double,micro>(Clock::now()-t).count());
        auto words=static_cast<uint32_t*>(ptr);
        for(uint32_t j=0;j<N;++j){
            check(words[N+j]==0x12340000u+frame*64+j/1024,"adjacent fill mismatch");
            auto got=words[j];check(got==0 || got==0xffff00ffu,"unexpected RGBA");
            auto fract=[](float v){return v-floorf(v);};
            float x=j%W,y=j/W;
            auto visible=[&](float dot){return fract(52.9829189f*fract(dot))<cutoff;};
            float ax=0.06711056f,ay=0.00583715f;
            bool ref=visible(x*ax+y*ay);
            if(bool(got)!=ref){
                check(visible(fmaf(x,ax,y*ay))==bool(got)||visible(fmaf(y,ay,x*ax))==bool(got),"dither mismatch");
                ++borderline;
            }
            hash^=got;hash*=1099511628211ull;
        }
    }
    sort(times.begin(),times.end());
    printf("PASS 200 frames, 13107200 pixels, 13107200 fill words, FMA differences %u hash %016llx median_us %.3f p95_us %.3f\n",
        borderline,(unsigned long long)hash,times[90],times[170]);
    vkDestroyFence(d,fence,nullptr);vkDestroyCommandPool(d,pool,nullptr);
    vkDestroyPipeline(d,pipe,nullptr);vkDestroyPipelineLayout(d,layout,nullptr);

    vkDestroyFramebuffer(d,fb,nullptr);vkDestroyRenderPass(d,rp,nullptr);
    vkDestroyImageView(d,iv,nullptr);vkDestroyImage(d,image,nullptr);vkFreeMemory(d,mem,nullptr);
    vkUnmapMemory(d,bm);vkDestroyBuffer(d,b,nullptr);vkFreeMemory(d,bm,nullptr);
    vkDestroyDevice(d,nullptr);vkDestroyInstance(instance,nullptr);
}catch(const exception& e){fprintf(stderr,"FAIL %s\n",e.what());return 1;}
