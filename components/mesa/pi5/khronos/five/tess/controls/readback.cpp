// SPDX-License-Identifier: MIT
#include <vulkan/vulkan.h>
#if !defined(_WIN32) && !defined(PI_TRIAL) && !defined(SOFTWARE_TRIAL)
#error specify SOFTWARE_TRIAL or PI_TRIAL
#endif
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <string>
#include <fstream>
#define CHECK(test)                                                                                \
    do {                                                                                           \
        if (!(test)) {                                                                             \
            std::fprintf(stderr, "REFUSED %d %s\n", __LINE__, #test);                              \
            std::exit(2);                                                                          \
        }                                                                                          \
    } while (0)
#define OK(test) CHECK((test) == VK_SUCCESS)
template <class T> T info(VkStructureType type) {
    T t{};
    t.sType = type;
    return t;
}
#include "programs.hpp"
static VkShaderModule load(VkDevice d, unsigned id) {
    const auto &w = programs[id];
    CHECK(w.size() > 5 && w[0] == 0x07230203);
    auto m = info<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    m.pCode = w.data();
    m.codeSize = w.size() * sizeof(uint32_t);
    VkShaderModule out{};
    OK(vkCreateShaderModule(d, &m, nullptr, &out));
    return out;
}
#if defined(PI_TRIAL) || defined(SOFTWARE_TRIAL)
#include <poll.h>
#include <unistd.h>
#include <cerrno>
#ifdef PI_TRIAL
#ifdef SOFTWARE_TRIAL
#error incompatible providers
#endif
#define GROUP_GRID
#include "live.hpp"
static grouping::Session session;
static_assert(grouping::lastStep == 12);
#else
static unsigned next = 0;
#endif
static void observe(unsigned step) {
#ifdef PI_TRIAL
    CHECK(session.observe(step));
#else
    CHECK(step == next++ && step <= 12);
#endif
}
static void authorize(bool dep) {
#ifdef PI_TRIAL
    constexpr auto label = "V3D 7.1.10.2";
#else
    constexpr auto label = "software";
#endif
    CHECK(std::fprintf(stderr, "READY tess provider=%s dep=%d draws=10 queries=10 words=640\n",
                       label, int(dep)) > 0 &&
          !std::fflush(stderr));
    pollfd poller{STDIN_FILENO, POLLIN, 0};
    char ack = 0;
    CHECK(poll(&poller, 1, 8000) == 1 && (poller.revents & POLLIN) &&
          read(STDIN_FILENO, &ack, 1) == 1 && ack == 'G');
}
#else
static void observe(unsigned) {}
static void authorize(bool) {}
#endif
static void run(VkPhysicalDevice phys, bool dependent) {
    VkPhysicalDeviceProperties prop{};
    vkGetPhysicalDeviceProperties(phys, &prop);
    CHECK(prop.apiVersion >= VK_API_VERSION_1_4);
    auto dr = info<VkPhysicalDeviceDynamicRenderingFeatures>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES);
    auto feat = info<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    feat.pNext = &dr;
    vkGetPhysicalDeviceFeatures2(phys, &feat);
    CHECK(dr.dynamicRendering && feat.features.tessellationShader &&
          feat.features.vertexPipelineStoresAndAtomics);
    CHECK(feat.features.pipelineStatisticsQuery);
    uint32_t n = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &n, nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &n, families.data());
    uint32_t family = 0;
    while (family < n && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT))
        ++family;
    CHECK(family < n);
    const float priority = 1.f;
    auto q = info<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    q.queueFamilyIndex = family;
    VkPhysicalDeviceFeatures f{};
    f.pipelineStatisticsQuery = f.tessellationShader = f.vertexPipelineStoresAndAtomics = VK_TRUE;
    auto dev = info<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    dev.pNext = &dr;
    dev.pEnabledFeatures = &f;
    dev.pQueueCreateInfos = &q;
    dev.queueCreateInfoCount = 1;
    VkDevice d{};
    OK(vkCreateDevice(phys, &dev, nullptr, &d));
    observe(1);
    VkQueue queue{};
    vkGetDeviceQueue(d, family, 0, &queue);
    auto beginRendering =
        reinterpret_cast<PFN_vkCmdBeginRendering>(vkGetDeviceProcAddr(d, "vkCmdBeginRendering"));
    auto endRendering =
        reinterpret_cast<PFN_vkCmdEndRendering>(vkGetDeviceProcAddr(d, "vkCmdEndRendering"));
    auto discard = reinterpret_cast<PFN_vkCmdSetRasterizerDiscardEnable>(
        vkGetDeviceProcAddr(d, "vkCmdSetRasterizerDiscardEnable"));
    CHECK(beginRendering && endRendering && discard);
    auto sl =
        info<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    VkDescriptorSetLayoutBinding b{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                   VK_SHADER_STAGE_VERTEX_BIT, nullptr};
    b.stageFlags =
        VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
    sl.bindingCount = 1;
    sl.pBindings = &b;
    VkDescriptorSetLayout set{};
    OK(vkCreateDescriptorSetLayout(d, &sl, nullptr, &set));
    auto pl = info<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &set;
    VkPipelineLayout layout{};
    OK(vkCreatePipelineLayout(d, &pl, nullptr, &layout));
    auto vs =
        info<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
    vs.module = load(d, 0);
    vs.pName = "main";
    vs.stage = VK_SHADER_STAGE_VERTEX_BIT;
    auto fs = vs;
    fs.module = load(d, 5);
    fs.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    auto tc = vs;
    tc.module = load(d, dependent ? 3 : 1);
    tc.stage = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
    auto te = vs;
    te.module = load(d, dependent ? 4 : 2);
    te.stage = VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
    VkPipelineShaderStageCreateInfo stages[] = {vs, tc, te, fs};
    auto tess = info<VkPipelineTessellationStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO);
    tess.patchControlPoints = 1;
    auto vi = info<VkPipelineVertexInputStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
    auto ia = info<VkPipelineInputAssemblyStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
    ia.topology = VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
    VkViewport viewport{0, 0, 8, 8, 0, 1};
    VkRect2D rect{{0, 0}, {8, 8}};
    auto vp = info<VkPipelineViewportStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
    vp.viewportCount = vp.scissorCount = 1;
    vp.pViewports = &viewport;
    vp.pScissors = &rect;
    auto rs = info<VkPipelineRasterizationStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
    rs.lineWidth = 1.f;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    auto ms = info<VkPipelineMultisampleStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    auto cb = info<VkPipelineColorBlendStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
    auto rendering =
        info<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
    auto pipeline =
        info<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
    pipeline.pNext = &rendering;
    pipeline.pVertexInputState = &vi;
    pipeline.pInputAssemblyState = &ia;
    pipeline.pViewportState = &vp;
    pipeline.pRasterizationState = &rs;
    pipeline.pMultisampleState = &ms;
    pipeline.pColorBlendState = &cb;
    pipeline.pTessellationState = &tess;
    pipeline.layout = layout;
    pipeline.pStages = stages;
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    const uint32_t words = 64;
    auto buf = info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    buf.size = words * sizeof(uint32_t);
    buf.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    OK(vkCreateBuffer(d, &buf, nullptr, &buffer));
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(d, buffer, &req);
    VkPhysicalDeviceMemoryProperties mem{};
    vkGetPhysicalDeviceMemoryProperties(phys, &mem);
    auto alloc = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    alloc.allocationSize = req.size;
    auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t index = 0;
    while (index < mem.memoryTypeCount &&
           (!(req.memoryTypeBits & (1u << index)) ||
            (mem.memoryTypes[index].propertyFlags & flags) != VkMemoryPropertyFlags(flags)))
        ++index;
    CHECK(index < mem.memoryTypeCount);
    alloc.memoryTypeIndex = index;
    OK(vkAllocateMemory(d, &alloc, nullptr, &memory));
    OK(vkBindBufferMemory(d, buffer, memory, 0));
    void *mapped = nullptr;
    OK(vkMapMemory(d, memory, 0, VK_WHOLE_SIZE, 0, &mapped));
    auto data = static_cast<uint32_t *>(mapped);
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
    auto poolInfo = info<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
    poolInfo.maxSets = poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &size;
    VkDescriptorPool pool{};
    OK(vkCreateDescriptorPool(d, &poolInfo, nullptr, &pool));
    auto ds = info<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    ds.descriptorSetCount = 1;
    ds.descriptorPool = pool;
    ds.pSetLayouts = &set;
    VkDescriptorSet binding{};
    OK(vkAllocateDescriptorSets(d, &ds, &binding));
    VkDescriptorBufferInfo range{buffer, 0, buf.size};
    auto write = info<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
    write.dstSet = binding;
    write.descriptorCount = 1;
    write.pBufferInfo = &range;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    vkUpdateDescriptorSets(d, 1, &write, 0, nullptr);
    auto cp = info<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    cp.queueFamilyIndex = family;
    cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool commands{};
    OK(vkCreateCommandPool(d, &cp, nullptr, &commands));
    auto ca = info<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    ca.commandPool = commands;
    ca.commandBufferCount = 1;
    VkCommandBuffer cmd{};
    OK(vkAllocateCommandBuffers(d, &ca, &cmd));
    auto fenceInfo = info<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    VkFence fence{};
    OK(vkCreateFence(d, &fenceInfo, nullptr, &fence));
    VkQueryPool queries{};
    auto qi = info<VkQueryPoolCreateInfo>(VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO);
    qi.queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS;
    qi.queryCount = 1;
    qi.pipelineStatistics =
        VK_QUERY_PIPELINE_STATISTIC_TESSELLATION_CONTROL_SHADER_PATCHES_BIT |
        VK_QUERY_PIPELINE_STATISTIC_TESSELLATION_EVALUATION_SHADER_INVOCATIONS_BIT;
    OK(vkCreateQueryPool(d, &qi, nullptr, &queries));
    authorize(dependent);
    unsigned draws = 0;
    auto dyn = info<VkPipelineDynamicStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
    VkDynamicState state = VK_DYNAMIC_STATE_RASTERIZER_DISCARD_ENABLE;
    dyn.dynamicStateCount = 1;
    dyn.pDynamicStates = &state;
    for (int mode : {0, 3, 1, 2, 4, 0}) {
        rs.rasterizerDiscardEnable = mode == 1 || mode == 2 || mode == 4;
        pipeline.pDynamicState = mode >= 3 ? &dyn : nullptr;
        pipeline.stageCount = mode == 2 ? 3 : 4;
        VkPipeline pipe{};
        OK(vkCreateGraphicsPipelines(d, VK_NULL_HANDLE, 1, &pipeline, nullptr, &pipe));
        for (unsigned cycle = 0; cycle < (mode >= 3 ? 3u : 1u); ++cycle) {
            const bool off =
                mode >= 3 ? ((cycle + mode) & 1) != 0 : rs.rasterizerDiscardEnable != 0;
            const auto guard = [draws](unsigned j) { return 0xcafe0000u + draws * 128u + j; };
            for (unsigned j = 0; j < words; ++j)
                data[j] = j >= 8 && j < 12 ? 0 : guard(j);
            auto begin =
                info<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
            OK(vkBeginCommandBuffer(cmd, &begin));
            auto render = info<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
            render.renderArea = rect;
            render.layerCount = 1;
            vkCmdResetQueryPool(cmd, queries, 0, 1);
            vkCmdBeginQuery(cmd, queries, 0, 0);
            beginRendering(cmd, &render);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
            if (mode >= 3)
                discard(cmd, off);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &binding, 0,
                                    nullptr);
            vkCmdDraw(cmd, 1, 1, 0, 0);
            endRendering(cmd);
            vkCmdEndQuery(cmd, queries, 0);
            auto barrier = info<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
            barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd,
                                 VK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT |
                                     VK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT,
                                 VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, nullptr, 0,
                                 nullptr);
            OK(vkEndCommandBuffer(cmd));
            auto submit = info<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &cmd;
            OK(vkQueueSubmit(queue, 1, &submit, fence));
            OK(vkWaitForFences(d, 1, &fence, VK_TRUE, 250000000ull));
            OK(vkResetFences(d, 1, &fence));
            uint64_t counts[3]{};
            OK(vkGetQueryPoolResults(d, queries, 0, 1, sizeof counts, counts, sizeof counts,
                                     VK_QUERY_RESULT_64_BIT |
                                         VK_QUERY_RESULT_WITH_AVAILABILITY_BIT));
            observe(draws + 2);
            std::printf("QUERY index=%u patches=%llu invocations=%llu available=%d\n", draws,
                        (unsigned long long)counts[0], (unsigned long long)counts[1],
                        int(counts[2] != 0));
            CHECK(counts[2] && counts[0] == 1 && counts[1] >= 3);
            std::printf("DRAW dep=%d mode=%d off=%d tc=%u te=%u,%u,%u\n", int(dependent), mode,
                        int(off), data[11], data[8], data[9], data[10]);
            for (unsigned j = 0; j < words; ++j) {
                if (j >= 8 && j < 11) {
                    // A TES may be evaluated more than once at the same coordinate.
                    CHECK(data[j] > 0 && data[j] < 0xcafe0000u);
                    continue;
                }
                uint32_t want = j == 11 ? 1u : j >= 16 && j < 20 ? 124u + j - 16 : guard(j);
                if (data[j] != want)
                    std::fprintf(stderr, "BAD word=%u expected=%u got=%u\n", j, want, data[j]);
                CHECK(data[j] == want);
            }
            ++draws;
        }
        vkDestroyPipeline(d, pipe, nullptr);
    }
    CHECK(draws == 10);
    observe(12);
    vkDestroyQueryPool(d, queries, nullptr);
    vkDestroyFence(d, fence, nullptr);
    vkDestroyCommandPool(d, commands, nullptr);
    vkDestroyDescriptorPool(d, pool, nullptr);
    vkUnmapMemory(d, memory);
    vkDestroyBuffer(d, buffer, nullptr);
    vkFreeMemory(d, memory, nullptr);
    vkDestroyShaderModule(d, tc.module, nullptr);
    vkDestroyShaderModule(d, te.module, nullptr);
    vkDestroyShaderModule(d, vs.module, nullptr);
    vkDestroyShaderModule(d, fs.module, nullptr);
    vkDestroyPipelineLayout(d, layout, nullptr);
    vkDestroyDescriptorSetLayout(d, set, nullptr);
    vkDestroyDevice(d, nullptr);
}
int main(int argc, char **argv) {
    CHECK(argc == 3);
    bool dep = std::string(argv[2]) == "dependent";
    CHECK(dep || std::string(argv[2]) == "independent");
#ifndef _WIN32
    alarm(15);
#endif
    for (auto key : {"VK_INSTANCE_LAYERS", "VK_LAYER_PATH", "VK_ICD_FILENAMES", "LD_PRELOAD",
                     "LD_AUDIT", "MESA_VK_VERSION_OVERRIDE", "MESA_VK_DEVICE_SELECT"})
        CHECK(!std::getenv(key));
#ifdef _WIN32
    CHECK(!std::getenv("VK_DRIVER_FILES"));
    std::string name = argv[1];
    CHECK(name == "Intel(R) Arc(TM) B580 Graphics" || name == "NVIDIA GeForce GTX 1070 Ti" ||
          name == "AMD Radeon(TM) Graphics");
#else
#ifdef PI_TRIAL
    CHECK(session.open(argv[1]));
    std::string name = "V3D 7.1.10.2";
#else
    CHECK(access("/dev/dri", F_OK) != 0 && errno == ENOENT);
    CHECK(std::string(argv[1]) == "software" && std::getenv("VK_DRIVER_FILES"));
    std::string name = "llvmpipe (LLVM 19.1.7, 128 bits)";
#endif
#endif
    auto app = info<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.apiVersion = VK_API_VERSION_1_4;
    auto ci = info<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    ci.pApplicationInfo = &app;
    VkInstance instance{};
    OK(vkCreateInstance(&ci, nullptr, &instance));
    uint32_t count = 0;
    OK(vkEnumeratePhysicalDevices(instance, &count, nullptr));
    CHECK(count && count <= 16);
    std::vector<VkPhysicalDevice> devices(count);
    OK(vkEnumeratePhysicalDevices(instance, &count, devices.data()));
    VkPhysicalDevice selected{};
    for (auto phys : devices) {
        VkPhysicalDeviceProperties prop{};
        vkGetPhysicalDeviceProperties(phys, &prop);
        if (prop.deviceName != name)
            continue;
        CHECK(!selected);
#ifdef _WIN32
        CHECK(prop.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ||
              prop.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU);
#else
#ifdef PI_TRIAL
        CHECK(count == 1 && grouping::identity(phys, prop));
#else
        CHECK(prop.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU && count == 1);
#endif
#endif
        selected = phys;
        std::printf("PROVIDER %s api=%u driver=%u\n", prop.deviceName, prop.apiVersion,
                    prop.driverVersion);
    }
    CHECK(selected);
    observe(0);
    run(selected, dep);
    vkDestroyInstance(instance, nullptr);
    std::puts("PASS pipelines=6 draws=10 queries=10 words=640");
}
