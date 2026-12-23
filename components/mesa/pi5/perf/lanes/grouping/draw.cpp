// SPDX-License-Identifier: MIT
// Default builds only record commands offline. GROUP_BOUNDED adds a supervised readback.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>
#include <vulkan/vulkan.h>

#define VK(call)                                                                                 \
    do {                                                                                         \
        if ((call) != VK_SUCCESS) {                                                              \
            std::fprintf(stderr, "FAIL %d\n", __LINE__);                                         \
            return 1;                                                                            \
        }                                                                                        \
    } while (0)
template <class T> T init(VkStructureType kind) {
    T x{};
    x.sType = kind;
    return x;
}
#if defined(SOFTWARE_REFERENCE) || defined(GROUP_BOUNDED)
#define VERIFY_OUTPUT
#endif
#ifdef GROUP_BOUNDED
#include "programs.hpp"
#include <poll.h>
#include <signal.h>
#ifdef SOFTWARE_REFERENCE
constexpr const char *identityText = "device       = software\ndriver       = llvmpipe\n";
#else
#include "live.hpp"
static_assert(grouping::lastStep == 12);
constexpr const char *identityText = "device       = V3D 7.1.10.2\ndriver       = V3DV Mesa / "
                                     "Mesa 27.0.0-devel (git-5040b58efe)\n";
#endif
static bool authorize() {
    if (std::fprintf(stderr, "%sREADY drawgs count=10 queries=5 bytes=65536\n", identityText) <
            0 ||
        std::fflush(stderr))
        return false;
    pollfd f{STDIN_FILENO, POLLIN, 0};
    char ack = 0;
    return poll(&f, 1, 8000) == 1 && (f.revents & POLLIN) && read(STDIN_FILENO, &ack, 1) == 1 &&
           ack == 'G';
}
#endif
#if defined(GROUP_BOUNDED) && !defined(SOFTWARE_REFERENCE)
int main(int argc, char **argv) {
    alarm(15);
    grouping::Session session;
    if (argc != 2 || !session.open(argv[1]))
        return 73;
#else
int main() {
    if (access("/dev/dri", F_OK) == 0 || errno != ENOENT)
        return 73;
#endif
    VkInstance i{};
    auto ai = init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    ai.apiVersion = VK_API_VERSION_1_3;
    auto ci = init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    ci.pApplicationInfo = &ai;
    VK(vkCreateInstance(&ci, nullptr, &i));
    VkPhysicalDevice gpu{};
    uint32_t n = 1;
    VK(vkEnumeratePhysicalDevices(i, &n, &gpu));
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(gpu, &props);
#ifdef VERIFY_OUTPUT
#ifdef SOFTWARE_REFERENCE
    if (n != 1 || props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU ||
        strcmp(props.deviceName, "llvmpipe (LLVM 19.1.7, 128 bits)"))
        return 72;
#else
    if (n != 1 || !grouping::identity(gpu, props) || !session.observe(0))
        return 72;
#endif
    auto subprops = init<VkPhysicalDeviceSubgroupProperties>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES);
    auto p2 = init<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
    p2.pNext = &subprops;
    vkGetPhysicalDeviceProperties2(gpu, &p2);
    const uint32_t lanes = subprops.subgroupSize;
    if (!lanes || lanes > 128)
        return 78;
#ifdef GROUP_BOUNDED
    VkPhysicalDeviceFeatures features{};
    vkGetPhysicalDeviceFeatures(gpu, &features);
    const VkSubgroupFeatureFlags needOps =
        VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_BALLOT_BIT;
    if (!features.pipelineStatisticsQuery ||
        !(subprops.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT) ||
        (subprops.supportedOperations & needOps) != needOps ||
        !props.limits.minStorageBufferOffsetAlignment ||
        4096 % props.limits.minStorageBufferOffsetAlignment)
        return 76;
#ifndef SOFTWARE_REFERENCE
    if (lanes != 16)
        return 78;
#endif

#endif

#else
    auto *shim = std::getenv("LD_PRELOAD");
    if (!shim || !std::strstr(shim, "/libv3d_noop_drm_shim.so") || n != 1 ||
        strcmp(props.deviceName, "V3D 7.1.10.2"))
        return 72;
#endif
    VkPhysicalDeviceFeatures enabled{};
    enabled.pipelineStatisticsQuery = VK_TRUE;
    auto qi = init<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    float priority = 1.f;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    auto dc = init<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    dc.pEnabledFeatures = &enabled;
    auto renderingFeature = init<VkPhysicalDeviceDynamicRenderingFeatures>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES);
    auto support = init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    support.pNext = &renderingFeature;
    vkGetPhysicalDeviceFeatures2(gpu, &support);
    if (props.apiVersion < VK_API_VERSION_1_3 || !renderingFeature.dynamicRendering ||
        !support.features.fragmentStoresAndAtomics || !support.features.pipelineStatisticsQuery)
        return 76;
    if (!support.features.geometryShader)
        return 76;
    enabled.geometryShader = VK_TRUE;
    enabled.fragmentStoresAndAtomics = VK_TRUE;
    dc.pNext = &renderingFeature;
    dc.queueCreateInfoCount = 1;
    dc.pQueueCreateInfos = &qi;
    VkDevice d{};
    VK(vkCreateDevice(gpu, &dc, nullptr, &d));
#ifdef GROUP_BOUNDED
#ifndef SOFTWARE_REFERENCE
    if (!session.observe(1))
        return 77;
#endif
    if (!authorize())
        return 74;
#endif
    VkQueue q{};
    vkGetDeviceQueue(d, 0, 0, &q);
    VkBuffer buf{};
    auto bi = init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    bi.size = 65536;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VK(vkCreateBuffer(d, &bi, nullptr, &buf));
    VkMemoryRequirements mr{};
    vkGetBufferMemoryRequirements(d, buf, &mr);
    VkDeviceMemory mem{};
    auto ma = init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    if (!mr.memoryTypeBits || mr.size < bi.size || mr.size > (1u << 20))
        return 75;
    ma.allocationSize = mr.size;
    ma.memoryTypeIndex = __builtin_ctz(mr.memoryTypeBits);
    VK(vkAllocateMemory(d, &ma, nullptr, &mem));
    VK(vkBindBufferMemory(d, buf, mem, 0));
#ifdef VERIFY_OUTPUT
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
    const uint32_t need =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if ((memory.memoryTypes[ma.memoryTypeIndex].propertyFlags & need) != need)
        return 79;
    void *mapped = nullptr;
    VK(vkMapMemory(d, mem, 0, bi.size, 0, &mapped));
    auto data = static_cast<uint32_t *>(mapped);
#endif
    auto dl = init<VkDescriptorSetLayoutCreateInfo>(
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    VkDescriptorSetLayoutBinding b{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                   VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    dl.bindingCount = 1;
    dl.pBindings = &b;
    VkDescriptorSetLayout layout{};
    VK(vkCreateDescriptorSetLayout(d, &dl, nullptr, &layout));
    auto pc = init<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
    VkDescriptorPoolSize ps{b.descriptorType, 1};
    pc.poolSizeCount = 1;
    pc.pPoolSizes = &ps;
    pc.maxSets = 1;
    VkDescriptorPool pool{};
    VK(vkCreateDescriptorPool(d, &pc, nullptr, &pool));
    auto sa = init<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    sa.descriptorPool = pool;
    sa.descriptorSetCount = 1;
    sa.pSetLayouts = &layout;
    VkDescriptorSet set{};
    VK(vkAllocateDescriptorSets(d, &sa, &set));
    auto w = init<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
    VkDescriptorBufferInfo info{buf, 0, bi.size};
    info.offset = 4096;
    info.range = 2048;
    w.dstSet = set;
    w.descriptorCount = 1;
    w.descriptorType = b.descriptorType;
    w.pBufferInfo = &info;
    vkUpdateDescriptorSets(d, 1, &w, 0, nullptr);
    auto pl = init<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &layout;
    VkPipelineLayout pipeline{};
    VK(vkCreatePipelineLayout(d, &pl, nullptr, &pipeline));
    auto cp = init<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    VkCommandPool commands{};
    VK(vkCreateCommandPool(d, &cp, nullptr, &commands));
    auto ca = init<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    ca.commandPool = commands;
    ca.commandBufferCount = 1;
    VkCommandBuffer cmd{};
    VK(vkAllocateCommandBuffers(d, &ca, &cmd));
    auto fi = init<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    VkFence fence{};
    VK(vkCreateFence(d, &fi, nullptr, &fence));
    auto query = init<VkQueryPoolCreateInfo>(VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO);
    query.queryCount = 1;
    query.queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS;
    query.pipelineStatistics = VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_VERTICES_BIT |
                               VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_PRIMITIVES_BIT |
                               VK_QUERY_PIPELINE_STATISTIC_VERTEX_SHADER_INVOCATIONS_BIT |
                               VK_QUERY_PIPELINE_STATISTIC_GEOMETRY_SHADER_INVOCATIONS_BIT |
                               VK_QUERY_PIPELINE_STATISTIC_GEOMETRY_SHADER_PRIMITIVES_BIT |
                               VK_QUERY_PIPELINE_STATISTIC_FRAGMENT_SHADER_INVOCATIONS_BIT;
    VkQueryPool stats{};
    VK(vkCreateQueryPool(d, &query, nullptr, &stats));
    VkPipelineShaderStageCreateInfo stages[3]{};
    for (int op = 0; op < 3; ++op) {
#ifdef GROUP_BOUNDED
        const auto &spv = programs[op];
        const size_t size = spv.size() * sizeof(uint32_t);
#else
        std::ifstream f(std::to_string(op) + ".spv", std::ios::binary | std::ios::ate);
        auto size = f.tellg();
        if (size <= 0 || size > 65536 || size % 4)
            return 87;
        std::vector<uint32_t> spv(size / 4);
        f.seekg(0);
        if (!f.read(reinterpret_cast<char *>(spv.data()), size))
            return 88;
#endif
        auto sm = init<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        sm.pCode = spv.data();
        sm.codeSize = size;
        auto &stage = stages[op];
        stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stage.stage = op == 2 ? VK_SHADER_STAGE_GEOMETRY_BIT
                      : op    ? VK_SHADER_STAGE_FRAGMENT_BIT
                              : VK_SHADER_STAGE_VERTEX_BIT;
        stage.pName = "main";
        VK(vkCreateShaderModule(d, &sm, nullptr, &stage.module));
    }
    auto vi = init<VkPipelineVertexInputStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
    auto ia = init<VkPipelineInputAssemblyStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport viewport{0, 0, 16, 16, 0, 1};
    VkRect2D rect{{0, 0}, {16, 16}};
    auto vp = init<VkPipelineViewportStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
    vp.viewportCount = vp.scissorCount = 1;
    vp.pViewports = &viewport;
    vp.pScissors = &rect;
    auto rs = init<VkPipelineRasterizationStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
    rs.lineWidth = 1.f;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    auto ms = init<VkPipelineMultisampleStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    auto cb = init<VkPipelineColorBlendStateCreateInfo>(
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
    auto rendering =
        init<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
    auto p = init<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
    p.pNext = &rendering;
    p.layout = pipeline;
    p.stageCount = 3;
    p.pStages = stages;
    p.pVertexInputState = &vi;
    p.pInputAssemblyState = &ia;
    p.pViewportState = &vp;
    p.pRasterizationState = &rs;
    p.pMultisampleState = &ms;
    p.pColorBlendState = &cb;
    VkPipeline pipe{};
    VK(vkCreateGraphicsPipelines(d, VK_NULL_HANDLE, 1, &p, nullptr, &pipe));
    unsigned step = 0;
    for (uint32_t instances : {1u, 5u, 6u, 16u, 17u}) {
        for (unsigned active = 0; active <= 1; ++active) {
#ifdef VERIFY_OUTPUT
            std::memset(mapped, 0xa5, bi.size);
            std::memset(data + 1024, 0, 512 * sizeof(*data));
#endif
            auto begin =
                init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
            VK(vkBeginCommandBuffer(cmd, &begin));
            if (active) {
                vkCmdResetQueryPool(cmd, stats, 0, 1);
                vkCmdBeginQuery(cmd, stats, 0, 0);
            }
            auto pass = init<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
            pass.renderArea = rect;
            pass.layerCount = 1;
            vkCmdBeginRendering(cmd, &pass);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline, 0, 1, &set, 0,
                                    nullptr);
            vkCmdDraw(cmd, 3, instances, 0, 0);
            vkCmdEndRendering(cmd);
            if (active)
                vkCmdEndQuery(cmd, stats, 0);
            auto bar = init<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
            bar.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            bar.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                 VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &bar, 0, nullptr, 0, nullptr);
            VK(vkEndCommandBuffer(cmd));
            auto sub = init<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
            sub.commandBufferCount = 1;
            sub.pCommandBuffers = &cmd;
            VK(vkQueueSubmit(q, 1, &sub, fence));
#ifdef SOFTWARE_REFERENCE
            constexpr uint64_t waitNs = 3000000000ull;
#else
            constexpr uint64_t waitNs = 250000000;
#endif
            VK(vkWaitForFences(d, 1, &fence, VK_TRUE, waitNs));
            ++step;
#ifdef VERIFY_OUTPUT
            uint64_t values[7]{};
            if (active) {
                VK(vkGetQueryPoolResults(d, stats, 0, 1, sizeof values, values, sizeof values,
                                         VK_QUERY_RESULT_64_BIT |
                                             VK_QUERY_RESULT_WITH_AVAILABILITY_BIT));
                // Strict target for this full-coverage pattern, not a portable limit.
                if (!values[6] || values[0] != 3 * instances || values[1] != instances ||
                    values[2] != 3 * instances || values[3] != instances ||
                    values[4] != instances || values[5] != 256 * instances) {
                    std::fprintf(
                        stderr,
                        "COUNT_FAIL step=%u got=%llu,%llu,%llu,%llu,%llu,%llu available=%llu\n",
                        step, (unsigned long long)values[0], (unsigned long long)values[1],
                        (unsigned long long)values[2], (unsigned long long)values[3],
                        (unsigned long long)values[4], (unsigned long long)values[5],
                        (unsigned long long)values[6]);
                    return 82;
                }
            }
            for (uint32_t j = 0; j < bi.size / 4; ++j) {
                uint32_t idx = j - 1024;
                uint32_t expect = idx < 256   ? instances
                                  : idx < 512 ? (1u << instances) - 1
                                              : 0xa5a5a5a5u;
                if (data[j] != expect) {
                    std::fprintf(stderr, "WORD_FAIL step=%u index=%u expected=%u got=%u\n", step,
                                 j, expect, data[j]);
                    return 83;
                }
            }
#ifndef SOFTWARE_REFERENCE
            if (!session.observe(step + 1))
                return 80;
#endif
            if (std::printf("DRAW %u %u %u %llu %llu %llu %llu %llu %llu 16384\n", step,
                            instances, active, (unsigned long long)values[0],
                            (unsigned long long)values[1], (unsigned long long)values[2],
                            (unsigned long long)values[3], (unsigned long long)values[4],
                            (unsigned long long)values[5]) < 0)
                return 81;
#endif
            VK(vkResetFences(d, 1, &fence));
            VK(vkResetCommandPool(d, commands, 0));
        }
    }
#if defined(GROUP_BOUNDED) && !defined(SOFTWARE_REFERENCE)
    if (!session.observe(12))
        return 80;
#endif
#ifdef VERIFY_OUTPUT
    vkUnmapMemory(d, mem);
#endif
    vkDestroyPipeline(d, pipe, nullptr);
    for (auto &stage : stages)
        vkDestroyShaderModule(d, stage.module, nullptr);
    vkDestroyQueryPool(d, stats, nullptr);
    vkDestroyFence(d, fence, nullptr);
    vkDestroyCommandPool(d, commands, nullptr);
    vkDestroyPipelineLayout(d, pipeline, nullptr);
    vkDestroyDescriptorPool(d, pool, nullptr);
    vkDestroyDescriptorSetLayout(d, layout, nullptr);
    vkDestroyBuffer(d, buf, nullptr);
    vkFreeMemory(d, mem, nullptr);
    vkDestroyDevice(d, nullptr);
    vkDestroyInstance(i, nullptr);
#ifdef GROUP_BOUNDED
    if (step != 10 || std::puts("DRAW_GS_PASS draws=10 counts=5 words=163840") < 0 ||
        std::fflush(stdout))
        return 81;
#else
    std::puts("RECORD_PASS");
#endif
}
