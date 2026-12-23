// SPDX-License-Identifier: MIT
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>
#include <vulkan/vulkan.h>
#define VK(call)                                                                                   \
    do {                                                                                           \
        if ((call) != VK_SUCCESS) {                                                                \
            std::fprintf(stderr, "FAIL %d\n", __LINE__);                                           \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
template <class T> T init(VkStructureType kind) {
    T x{};
    x.sType = kind;
    return x;
}
#include "programs.hpp"
#include <algorithm>
#include <chrono>
#include <poll.h>
#include <signal.h>
#if defined(ON_PI) && (defined(TRACE_ONLY) || defined(SOFTWARE_REFERENCE))
#error Incompatible execution modes
#endif
#ifdef ON_PI
#include "live.hpp"
static_assert(grouping::lastStep == 82);
#endif
constexpr uint32_t items = 49152, offset = 1024, prefix = 16;
constexpr uint32_t words = 2 * offset + prefix + 9 * items, maxAllocation = 2u << 20;
constexpr uint32_t widths[] = {16, 32, 48, 64, 96, 128, 192, 256};
constexpr uint32_t channels[] = {1, 2, 4, 8, 4, 4};
constexpr uint32_t order[] = {0, 1, 7, 2, 6, 3, 5, 4};
static uint32_t bits(float f) {
    uint32_t a;
    std::memcpy(&a, &f, 4);
    return a;
}
#ifndef TRACE_ONLY
static bool verify(const uint32_t *data, unsigned width, unsigned count, unsigned round) {
    for (unsigned index = 0; index < words; ++index) {
        uint32_t want = 0xa5a5a5a5;
        if (index == offset)
            want = bits(round == 0 ? 0.5f : 1.f);
        if (index == offset + 1)
            want = bits(float(round + 1));
        if (index >= offset + prefix && index < words - offset) {
            const unsigned p = index - offset - prefix, id = p % items, ch = p / items;
            if (ch < count) {
                // Round zero uses a contracting recurrence. Every starting
                // value reaches exactly 2*b after at most 128 updates.
                unsigned add = ch + round + 1;
                want = bits(float(round ? id + add * (1024 / count) : add * 2));
            }
            if (ch == 8)
                want = ((id / width) << 8) | (id % width);
        }
        if (data[index] != want) {
            std::fprintf(stderr, "BAD_WORD %u expected=%08x actual=%08x\n", index, want,
                         data[index]);
            return false;
        }
    }
    return true;
}
#endif
int main(int argc, char **argv) {
#ifdef ON_PI
    alarm(15);
    grouping::Session session;
    if (argc != 3 || !session.open(argv[2]))
        return 73;
#else
    if (argc != 2 || access("/dev/dri", F_OK) == 0 || errno != ENOENT)
        return 73;
#endif
    if (std::strlen(argv[1]) != 1 || argv[1][0] < '0' || argv[1][0] > '5')
        return 71;
    const unsigned op = argv[1][0] - '0';
    VkInstance i{};
    auto ai = init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    ai.apiVersion = VK_API_VERSION_1_2;
    auto ci = init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    ci.pApplicationInfo = &ai;
    VK(vkCreateInstance(&ci, nullptr, &i));
    VkPhysicalDevice gpu{};
    uint32_t n = 1;
    VK(vkEnumeratePhysicalDevices(i, &n, &gpu));
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(gpu, &props);
#ifdef ON_PI
    const unsigned char uuid[] = {0xfd, 0x48, 0x02, 0xaa, 0xc8, 0x34, 0xd7, 0xf0,
                                  0x87, 0x6b, 0x86, 0x07, 0xe4, 0x8f, 0x64, 0x79};
    if (n != 1 || !grouping::identity(gpu, props) ||
        std::memcmp(props.pipelineCacheUUID, uuid, sizeof uuid) || !session.observe(0))
        return 72;
    const char *arm = "command";
#elif defined(SOFTWARE_REFERENCE)
    if (n != 1 || props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU ||
        strcmp(props.deviceName, "llvmpipe (LLVM 19.1.7, 128 bits)"))
        return 72;
    const char *arm = "software";
#else
    if (n != 1 || strcmp(props.deviceName, "V3D 7.1.10.2"))
        return 72;
    const char *arm = "offline";
#endif
    const auto &lim = props.limits;
    if (lim.maxComputeWorkGroupInvocations < 256 || lim.maxComputeWorkGroupSize[0] < 256 ||
        lim.maxComputeWorkGroupCount[0] < items / 16 || !lim.minStorageBufferOffsetAlignment ||
        (4 * offset) % lim.minStorageBufferOffsetAlignment ||
        lim.maxStorageBufferRange < 4 * (words - 2 * offset))
        return 76;
    VkPhysicalDeviceFeatures features{};
    vkGetPhysicalDeviceFeatures(gpu, &features);
    if (!features.pipelineStatisticsQuery || !features.robustBufferAccess)
        return 76;
    auto subgroup = init<VkPhysicalDeviceSubgroupProperties>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES);
    auto properties =
        init<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
    properties.pNext = &subgroup;
    vkGetPhysicalDeviceProperties2(gpu, &properties);
#ifndef SOFTWARE_REFERENCE
    if (subgroup.subgroupSize != 16)
        return 78;
#endif
    VkPhysicalDeviceFeatures enabled{};
    enabled.pipelineStatisticsQuery = VK_TRUE;
    enabled.robustBufferAccess = VK_TRUE;
    auto qi = init<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    float priority = 1.f;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    auto dc = init<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    dc.pEnabledFeatures = &enabled;
    dc.queueCreateInfoCount = 1;
    dc.pQueueCreateInfos = &qi;
    VkDevice d{};
    VK(vkCreateDevice(gpu, &dc, nullptr, &d));
#ifdef ON_PI
    if (!session.observe(1))
        return 77;
#endif
    if (std::fprintf(stderr, "READY sweep arm=%s mode=%u dispatches=80 items=49152\n", arm, op) <
            0 ||
        std::fflush(stderr))
        return 74;
    pollfd fd{STDIN_FILENO, POLLIN, 0};
    char ack{};
    if (poll(&fd, 1, 8000) != 1 || !(fd.revents & POLLIN) || read(STDIN_FILENO, &ack, 1) != 1 ||
        ack != 'G')
        return 74;
    VkQueue q{};
    vkGetDeviceQueue(d, 0, 0, &q);
    VkBuffer buf{};
    auto bi = init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    bi.size = 4 * words;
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
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
    const uint32_t need =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if ((memory.memoryTypes[ma.memoryTypeIndex].propertyFlags & need) != need)
        return 79;
    void *mapped = nullptr;
    VK(vkMapMemory(d, mem, 0, bi.size, 0, &mapped));
    auto data = static_cast<uint32_t *>(mapped);
    auto dl =
        init<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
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
    info.offset = 4096;
    info.range = bi.size - 8192;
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
    const auto &spv = programs[op];
    const size_t size = spv.size() * sizeof(uint32_t);
    auto sm = init<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    sm.pCode = spv.data();
    sm.codeSize = size;
    VkShaderModule mod{};
    VK(vkCreateShaderModule(d, &sm, nullptr, &mod));
    VkPipeline pipes[8]{};
    for (unsigned j = 0; j < 8; ++j) {
        const auto width = widths[j];
        VkSpecializationMapEntry ent{0, 0, sizeof width};
        VkSpecializationInfo spec{1, &ent, sizeof width, &width};
        auto c = init<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
        c.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        c.stage.module = mod;
        c.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        c.stage.pName = "main";
        c.stage.pSpecializationInfo = &spec;
        c.layout = pipeline;
        VK(vkCreateComputePipelines(d, VK_NULL_HANDLE, 1, &c, nullptr, &pipes[j]));
    }
    unsigned step = 0;
    for (unsigned round = 0; round < 10; ++round)
        for (unsigned col = 0; col < 8; ++col) {
            unsigned slot = (order[col] + round + 6) % 8;
            const auto k = pipes[slot];
            const auto width = widths[slot], groups = items / width;
            bool active = round == 0;
            std::memset(data, 0xa5, bi.size);
            data[offset] = bits(active ? 0.5f : 1.f);
            data[offset + 1] = bits(float(round + 1));
            auto cb = init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
            VK(vkBeginCommandBuffer(cmd, &cb));
            if (active) {
                vkCmdResetQueryPool(cmd, stats, 0, 1);
                vkCmdBeginQuery(cmd, stats, 0, 0);
            }
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, k);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline, 0, 1, &set, 0,
                                    nullptr);
            vkCmdDispatch(cmd, groups, 1, 1);
            if (active)
                vkCmdEndQuery(cmd, stats, 0);
            auto bar = init<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
            bar.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            bar.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                 VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &bar, 0, nullptr, 0, nullptr);
            VK(vkEndCommandBuffer(cmd));
            auto sub = init<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
            sub.commandBufferCount = 1;
            sub.pCommandBuffers = &cmd;
            const auto start = std::chrono::steady_clock::now();
            VK(vkQueueSubmit(q, 1, &sub, fence));
            VK(vkWaitForFences(d, 1, &fence, VK_TRUE, 250000000));
            auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                          std::chrono::steady_clock::now() - start)
                          .count();
            if (ns <= 0 || ns > 250000000)
                return 85;
            ++step;
#ifndef TRACE_ONLY
            if (active) {
                uint64_t result[2]{};
                VK(vkGetQueryPoolResults(d, stats, 0, 1, sizeof(result), result, sizeof(result),
                                         VK_QUERY_RESULT_64_BIT |
                                             VK_QUERY_RESULT_WITH_AVAILABILITY_BIT));
                if (!result[1] || result[0] != uint64_t(groups) * width) {
                    std::fprintf(stderr, "BAD_COUNT expected=%u got=%llu available=%llu\n",
                                 width * groups, (unsigned long long)result[0],
                                 (unsigned long long)result[1]);
                    return 82;
                }
            }
            if (!verify(data, width, channels[op], round))
                return 83;
#ifdef ON_PI
            if (!session.observe(step + 1))
                return 80;
#endif
            if (std::printf("ROW %u %u %u %u %u %lld\n", step, round, width, groups,
                            active ? items : 0, (long long)ns) < 0)
                return 81;
#endif
            VK(vkResetFences(d, 1, &fence));
            VK(vkResetCommandPool(d, commands, 0));
        }
    vkUnmapMemory(d, mem);
#ifdef ON_PI
    if (!session.observe(grouping::lastStep))
        return 80;
#endif
    for (auto k : pipes)
        vkDestroyPipeline(d, k, nullptr);
    vkDestroyShaderModule(d, mod, nullptr);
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
    if (step != 80 || std::printf("END %s %u %u\n", arm, op, step) < 0 || std::fflush(stdout))
        return 81;
}
