// SPDX-License-Identifier: MIT
// Public Vulkan only. The gpu mode requires checked transfer results.
// The queue mode checks only submission and idle behavior under a no-op DRM shim.
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

static void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "check failed on line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(x) check((x), __LINE__)
#define CALL(x) do { VkResult rc = (x); if (rc != VK_SUCCESS) { \
    std::fprintf(stderr, "%s returned %d\n", #x, int(rc)); std::exit(1); } } while (0)

static VkShaderModule module(VkDevice dev, const char *file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    auto n = input.tellg();
    CHECK(n >= 20 && n <= 65536 && n % 4 == 0);
    std::vector<uint32_t> words(size_t(n) / 4);
    CHECK(input.seekg(0).read(reinterpret_cast<char *>(words.data()), n).good());
    CHECK(words[0] == 0x07230203);
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sm.codeSize = size_t(n);
    sm.pCode = words.data();
    VkShaderModule result{};
    CALL(vkCreateShaderModule(dev, &sm, nullptr, &result));
    return result;
}

static void project(VkDevice dev, const char *vert, const char *frag) {
    VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(float)};
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &range;
    VkPipelineLayout pl{};
    CALL(vkCreatePipelineLayout(dev, &layout, nullptr, &pl));
    VkAttachmentDescription output{};
    output.format = VK_FORMAT_R8G8B8A8_UNORM;
    output.samples = VK_SAMPLE_COUNT_1_BIT;
    output.loadOp = output.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    output.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference ref{0, output.finalLayout};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkRenderPassCreateInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    render.attachmentCount = render.subpassCount = 1;
    render.pAttachments = &output;
    render.pSubpasses = &sub;
    VkRenderPass rp{};
    CALL(vkCreateRenderPass(dev, &render, nullptr, &rp));
    VkPipelineShaderStageCreateInfo stages[] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, module(dev,vert), "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, module(dev,frag), "main", nullptr}
    };
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport viewport{0, 0, 640, 360, 0, 1};
    VkRect2D scissor{{0,0},{640,360}};
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    vp.pViewports = &viewport;
    vp.pScissors = &scissor;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pColorBlendState = &cb;
    gp.layout = pl;
    gp.renderPass = rp;
    VkPipeline pipeline{};
    CALL(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gp, nullptr, &pipeline));
    CHECK(pipeline);
    vkDestroyPipeline(dev,pipeline,nullptr);
    for (auto &stage : stages) vkDestroyShaderModule(dev,stage.module,nullptr);
    vkDestroyRenderPass(dev,rp,nullptr);
    vkDestroyPipelineLayout(dev,pl,nullptr);
    std::puts("project4 graphics_pipeline=1 draws=0");
}

int main(int argc,char **argv) {
    CHECK(argc == 4 || argc == 5);
    const bool gpu_copy=argc==5 && std::strcmp(argv[4],"gpu")==0;
    CHECK(argc==4 || gpu_copy || std::strcmp(argv[4],"queue")==0);
    const auto mib = std::strtoul(argv[3],nullptr,10);
    CHECK(mib == 64 || mib == 1024);
    const VkDeviceSize bytes = mib << 20;
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    VkInstance instance{};
    CALL(vkCreateInstance(&info,nullptr,&instance));
    VkPhysicalDevice gpu{};
    uint32_t n = 1;
    CALL(vkEnumeratePhysicalDevices(instance,&n,&gpu));
    CHECK(n == 1);
    VkPhysicalDeviceMaintenance3Properties allocation{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES};
    VkPhysicalDeviceVulkan13Properties limits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES,&allocation};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&limits};
    vkGetPhysicalDeviceProperties2(gpu,&props);
    auto &p = props.properties;
    CHECK(p.vendorID==0x8086 && p.deviceID==0x0a2e);
    std::printf("abi=%zu gpu=%04x:%04x maxBufferSize=%llu maxStorageBufferRange=%u\n",
        sizeof(void*)*8,p.vendorID,p.deviceID,(unsigned long long)limits.maxBufferSize,p.limits.maxStorageBufferRange);
    CHECK(bytes <= limits.maxBufferSize && bytes <= p.limits.maxStorageBufferRange);
    CALL(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&n,nullptr));
    std::vector<VkExtensionProperties> extensions(n);
    CALL(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&n,extensions.data()));
    bool indexing=false;
    for (const auto &ext:extensions)
        if (!std::strcmp(ext.extensionName,VK_EXT_SHADER_64BIT_INDEXING_EXTENSION_NAME))
            indexing=true;
    std::printf("allocation_limit=%llu indexing_extension=%d\n",
                (unsigned long long)allocation.maxMemoryAllocationSize,int(indexing));
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,nullptr);
    std::vector<VkQueueFamilyProperties> queues(n);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,queues.data());
    uint32_t family = 0;
    while (family < n && !(queues[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
    CHECK(family < n);
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = family;
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    ci.queueCreateInfoCount = 1;
    ci.pQueueCreateInfos = &q;
    VkDevice dev{};
    CALL(vkCreateDevice(gpu,&ci,nullptr,&dev));
    project(dev,argv[1],argv[2]);
    VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bc.size = bytes;
    bc.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
               VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buffer{};
    CALL(vkCreateBuffer(dev,&bc,nullptr,&buffer));
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(dev,buffer,&req);
    VkPhysicalDeviceMemoryProperties types{};
    vkGetPhysicalDeviceMemoryProperties(gpu,&types);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize=req.size;
    constexpr auto flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (;ai.memoryTypeIndex<types.memoryTypeCount;++ai.memoryTypeIndex)
        if ((req.memoryTypeBits & (1u<<ai.memoryTypeIndex)) &&
            (types.memoryTypes[ai.memoryTypeIndex].propertyFlags & flags)==flags) break;
    CHECK(ai.memoryTypeIndex<types.memoryTypeCount);
    VkDeviceMemory mem{};
    CALL(vkAllocateMemory(dev,&ai,nullptr,&mem));
    CALL(vkBindBufferMemory(dev,buffer,mem,0));
    const auto pattern=[](uint32_t i){return i*2654435761u+0x564b0001u;};
    const uint32_t words=uint32_t(bytes/4);
    auto map=[&](VkDeviceSize off,VkDeviceSize size){
        void *ptr=nullptr;
        CALL(vkMapMemory(dev,mem,off,size,0,&ptr));
        CHECK(ptr);
        return static_cast<uint32_t *>(ptr);
    };
    auto *data=map(0,VK_WHOLE_SIZE);
    for (uint32_t i=0;i<words;++i) data[i]=pattern(i);
    vkUnmapMemory(dev,mem);
    data=map(bytes/2,bytes/2);
    for (uint32_t i=0;i<words/2;++i) {
        CHECK(data[i]==pattern(i+words/2));
        data[i]=~data[i];
    }
    vkUnmapMemory(dev,mem);
    data=map(0,VK_WHOLE_SIZE);
    for (uint32_t i=0;i<words;++i) CHECK(data[i]==(i>=words/2 ? ~pattern(i):pattern(i)));
    vkUnmapMemory(dev,mem);
    if (argc == 5) {
        // This optional probe observes queued reference tracking and retirement.
        // No copy result is inferred from a simulated command processor.
        VkQueue queue{};
        vkGetDeviceQueue(dev,family,0,&queue);
        VkCommandPoolCreateInfo pool_info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool_info.queueFamilyIndex=family;
        VkCommandPool pool{};
        CALL(vkCreateCommandPool(dev,&pool_info,nullptr,&pool));
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool=pool;
        allocate.commandBufferCount=1;
        VkCommandBuffer cmd{};
        CALL(vkAllocateCommandBuffers(dev,&allocate,&cmd));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        CALL(vkBeginCommandBuffer(cmd,&begin));
        VkBufferCopy span{0,bytes/2,bytes/2};
        vkCmdCopyBuffer(cmd,buffer,buffer,1,&span);
        VkMemoryBarrier visible{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        visible.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        visible.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                             0,1,&visible,0,nullptr,0,nullptr);
        CALL(vkEndCommandBuffer(cmd));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1;
        submit.pCommandBuffers=&cmd;
        std::fputs("queue begin\n",stderr);
        CALL(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
        CALL(vkQueueWaitIdle(queue));
        std::fputs("queue end\n",stderr);
        auto *first=map(0,VK_WHOLE_SIZE);
        if (gpu_copy) {
            for (uint32_t i=0;i<words;++i) CHECK(first[i]==pattern(i%(words/2)));
            // Poison every destination word so the second copy must execute.
            for (uint32_t i=words/2;i<words;++i) first[i]=~pattern(i-words/2);
        }
        std::fputs("mapped begin\n",stderr);
        CALL(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
        CALL(vkDeviceWaitIdle(dev));
        CHECK(*first==pattern(0));
        if (gpu_copy)
            for (uint32_t i=0;i<words;++i) CHECK(first[i]==pattern(i%(words/2)));
        std::fputs("mapped end\n",stderr);
        vkUnmapMemory(dev,mem);
        vkDestroyCommandPool(dev,pool,nullptr);
        if (gpu_copy) {
            first=map(0,VK_WHOLE_SIZE);
            for (uint32_t i=0;i<words;++i) CHECK(first[i]==pattern(i%(words/2)));
            vkUnmapMemory(dev,mem);
            std::printf("PASS copy bytes=%llu transfers=2 words=%u reload=1\n",
                        (unsigned long long)(bytes/2),3*words);
        } else {
            std::puts("queue idle=1 device idle=1 copy_unverified=2");
        }
    }
    vkDestroyBuffer(dev,buffer,nullptr);
    vkFreeMemory(dev,mem,nullptr);
    vkDestroyDevice(dev,nullptr);
    vkDestroyInstance(instance,nullptr);
    std::printf("PASS vulkan bytes=%llu maps=%d words=%u dispatch=0\n",
                (unsigned long long)bytes,argc-1+int(gpu_copy),words+words/2);
}
