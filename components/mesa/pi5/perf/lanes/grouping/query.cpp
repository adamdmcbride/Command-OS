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

#ifdef GROUP_GRID
#include "grid.hpp"
constexpr uint32_t groups = 4096, ops = 5, maxAllocation = grid::bytes + (1u << 16);
#define READY_LINE "READY grid dispatches=10 queries=5 bytes=8396800\n"
#define PASS_LINE "GRID_PASS dispatches=10 counts=5 words=20992000"
#else
constexpr uint32_t groups = 37, ops = 3, maxAllocation = 1u << 20;
#define READY_LINE "READY grouping dispatches=36 queries=18 bytes=65536\n"
#define PASS_LINE "GROUP_PASS dispatches=36 counts=18 words=589824"
#endif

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
constexpr const char *identityText = "device       = V3D 7.1.10.2\ndriver       = V3DV Mesa / "
                                     "Mesa 27.0.0-devel (git-5040b58efe)\n";
#endif
static bool authorize() {
    if (std::fprintf(stderr, "%s" READY_LINE, identityText) < 0 || std::fflush(stderr))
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
#ifdef GROUP_GRID
    ai.apiVersion = VK_API_VERSION_1_3;
#else
    ai.apiVersion = VK_API_VERSION_1_2;
#endif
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
    unsigned step = 0;
#endif
    unsigned checkedWords = 0, checkedQueries = 0;
#else
    if (n != 1 || strcmp(props.deviceName, "V3D 7.1.10.2"))
        return 72;
#endif
    VkPhysicalDeviceFeatures enabled{};
    enabled.pipelineStatisticsQuery = VK_TRUE;
#ifdef GROUP_GRID
    enabled.robustBufferAccess = VK_TRUE;
#endif
    auto qi = init<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    float priority = 1.f;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    auto dc = init<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    dc.pEnabledFeatures = &enabled;
#ifdef GROUP_GRID
    // The captured modules use SPIR-V 1.6 LocalSizeId. Match the benchmark's
    // robustness settings without enabling unrelated optional features.
    auto robust = init<VkPhysicalDeviceRobustness2FeaturesEXT>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT);
    auto v13 = init<VkPhysicalDeviceVulkan13Features>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
    auto available = init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    available.pNext = &v13;
    v13.pNext = &robust;
    vkGetPhysicalDeviceFeatures2(gpu, &available);
    if (!v13.maintenance4 || !robust.robustBufferAccess2 || !robust.robustImageAccess2 ||
        !robust.nullDescriptor || !available.features.robustBufferAccess ||
        props.apiVersion < VK_API_VERSION_1_3)
        return 76;
    v13 = init<VkPhysicalDeviceVulkan13Features>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
    v13.maintenance4 = VK_TRUE;
    v13.pNext = &robust;
    dc.pNext = &v13;
    const char *extension = VK_EXT_ROBUSTNESS_2_EXTENSION_NAME;
    dc.enabledExtensionCount = 1;
    dc.ppEnabledExtensionNames = &extension;
#endif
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
#ifdef GROUP_GRID
    bi.size = grid::bytes;
#else
    bi.size = 65536;
#endif
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VK(vkCreateBuffer(d, &bi, nullptr, &buf));
    VkMemoryRequirements mr{};
    vkGetBufferMemoryRequirements(d, buf, &mr);
    VkDeviceMemory mem{};
    auto ma = init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    if (!mr.memoryTypeBits || mr.size < bi.size || mr.size > maxAllocation)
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
                                   VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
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
#ifdef GROUP_GRID
    info.offset = 4096;
    info.range = 8u << 20;
#elif defined(GROUP_BOUNDED)
    info.offset = 4096;
    info.range = 16384;
#endif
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
    query.pipelineStatistics = VK_QUERY_PIPELINE_STATISTIC_COMPUTE_SHADER_INVOCATIONS_BIT;
    VkQueryPool stats{};
    VK(vkCreateQueryPool(d, &query, nullptr, &stats));
    for (int op = 0; op < int(ops); ++op) {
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
        VkShaderModule mod{};
        VK(vkCreateShaderModule(d, &sm, nullptr, &mod));
#ifdef GROUP_GRID
        for (uint32_t width : {16u}) {
#else
        for (uint32_t width : {1u, 15u, 16u, 17u, 32u, 64u}) {
#endif
#ifndef GROUP_BOUNDED
            std::fprintf(stderr, "BEGIN op=%d width=%u\n", op, width);
#endif
            VkSpecializationMapEntry ent{0, 0, sizeof width};
            VkSpecializationInfo spec{1, &ent, sizeof width, &width};
            auto c =
                init<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
            c.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            c.stage.module = mod;
            c.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
            c.stage.pName = "main";
#ifdef GROUP_GRID
            if (op < 4)
#endif
                c.stage.pSpecializationInfo = &spec;
            c.layout = pipeline;
            VkPipeline k{};
            VK(vkCreateComputePipelines(d, VK_NULL_HANDLE, 1, &c, nullptr, &k));
            for (int active = 0; active < 2; ++active) {
#ifdef VERIFY_OUTPUT
                std::memset(mapped, 0xa5, bi.size);
#endif
                auto cb =
                    init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
                VK(vkBeginCommandBuffer(cmd, &cb));
                if (active) {
                    vkCmdResetQueryPool(cmd, stats, 0, 1);
                    vkCmdBeginQuery(cmd, stats, 0, 0);
                }
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, k);
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline, 0, 1, &set,
                                        0, nullptr);
                vkCmdDispatch(cmd, groups, 1, 1);
                if (active)
                    vkCmdEndQuery(cmd, stats, 0);
#ifdef VERIFY_OUTPUT
                auto bar = init<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
                bar.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
                bar.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                     VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &bar, 0, nullptr, 0,
                                     nullptr);
#endif
                VK(vkEndCommandBuffer(cmd));
                auto sub = init<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
                sub.commandBufferCount = 1;
                sub.pCommandBuffers = &cmd;
                VK(vkQueueSubmit(q, 1, &sub, fence));
                VK(vkWaitForFences(d, 1, &fence, VK_TRUE, 250000000));
#ifdef VERIFY_OUTPUT
                if (active) {
                    uint64_t result[2]{};
                    VK(vkGetQueryPoolResults(
                        d, stats, 0, 1, sizeof(result), result, sizeof(result),
                        VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT));
                    if (!result[1] || result[0] != uint64_t(groups) * width) {
                        std::fprintf(stderr, "BAD_COUNT expected=%u got=%llu available=%llu\n",
                                     width * groups, (unsigned long long)result[0],
                                     (unsigned long long)result[1]);
                        return 82;
                    }
                    ++checkedQueries;
                }
                for (uint32_t index = 0; index < bi.size / sizeof(*data); ++index) {
                    // Unsigned wrap puts the prefix guard outside the output range.
                    const uint32_t j = index - uint32_t(info.offset / sizeof(*data));
#ifdef GROUP_GRID
                    const auto expected = grid::expected(op, j);
#else
                    uint32_t expected = j < 37 * width ? j : 0xa5a5a5a5;
                    if (op == 1 && j < 37 * width) {
                        // Check consecutive lanes on the two pinned implementations.
                        const uint32_t base = j - j % width;
                        const uint32_t first = (j % width) / lanes * lanes;
                        for (uint32_t k = first; k < first + lanes && k < width; ++k)
                            expected += (base + k) % 3 != 0;
                    }
#endif
#ifdef GROUP_GRID
                    if (!grid::matches(expected, data[index])) {
#else
                    if (data[index] != expected) {
#endif
                        std::fprintf(stderr, "BAD_WORD index=%u expected=%u got=%u\n", index,
                                     expected, data[index]);
                        return 83;
                    }
                    ++checkedWords;
                }
#endif
#ifdef GROUP_BOUNDED
                ++step;
#ifndef SOFTWARE_REFERENCE
                if (!session.observe(step + 1))
                    return 80;
#endif
                if (std::printf("CHECK %u %d %u %d %u %u\n", step, op, width, active,
                                active ? width * groups : 0, unsigned(bi.size / 4)) < 0)
                    return 81;
#endif
                VK(vkResetFences(d, 1, &fence));
                VK(vkResetCommandPool(d, commands, 0));
            }
            vkDestroyPipeline(d, k, nullptr);
        }
        vkDestroyShaderModule(d, mod, nullptr);
    }
#ifdef VERIFY_OUTPUT
    vkUnmapMemory(d, mem);
#ifdef GROUP_GRID
    if (checkedWords != 10 * grid::words || checkedQueries != 5)
#else
    if (checkedWords != 589824 || checkedQueries != 18)
#endif
        return 84;
#ifdef GROUP_BOUNDED
#ifndef SOFTWARE_REFERENCE
    if (!session.observe(grouping::lastStep))
        return 80;
#endif
#else
    std::printf("REFERENCE_PASS words=%u counts=%u lanes=%u\n", checkedWords, checkedQueries,
                lanes);
#endif
#endif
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
    if (step != 2 * checkedQueries || std::puts(PASS_LINE) < 0 || std::fflush(stdout))
        return 81;
#else
    std::puts("RECORD_PASS");
#endif
}
