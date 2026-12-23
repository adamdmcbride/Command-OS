// SPDX-License-Identifier: MIT
// Private offline no-device recorder or CPU reference. Never a supervised hardware client.
#ifdef GROUP_BOUNDED
#error "Offline test only"
#endif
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
#ifdef SOFTWARE_REFERENCE
#define VERIFY_OUTPUT
#endif
int main() {
    if (access("/dev/dri", F_OK) == 0 || errno != ENOENT)
        return 73;
    VkInstance i{};
    auto ai = init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    ai.apiVersion = VK_API_VERSION_1_2;
    auto ci = init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    ci.pApplicationInfo = &ai;
    VK(vkCreateInstance(&ci, nullptr, &i));
    VkPhysicalDevice gpu{};
    uint32_t n = 1;
    VK(vkEnumeratePhysicalDevices(i, &n, &gpu));
    if (n != 1)
        return 72;
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(gpu, &props);
#ifdef SOFTWARE_REFERENCE
    if (props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU ||
        strcmp(props.deviceName, "llvmpipe (LLVM 19.1.7, 128 bits)"))
        return 72;
#else
    if (strcmp(props.deviceName, "V3D 7.1.10.2"))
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
    VkPhysicalDeviceFeatures features{};
    vkGetPhysicalDeviceFeatures(gpu, &features);
    const VkSubgroupFeatureFlags needOps = VK_SUBGROUP_FEATURE_BASIC_BIT;
    if (!features.pipelineStatisticsQuery ||
        !(subprops.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT) ||
        (subprops.supportedOperations & needOps) != needOps ||
        props.limits.maxComputeWorkGroupInvocations < 256 ||
        props.limits.maxComputeWorkGroupSize[0] < 256 ||
        props.limits.maxComputeWorkGroupSize[1] < 8 ||
        props.limits.maxComputeSharedMemorySize < 1024 ||
        !props.limits.minStorageBufferOffsetAlignment ||
        4096 % props.limits.minStorageBufferOffsetAlignment)
        return 76;
#ifndef SOFTWARE_REFERENCE
    if (lanes != 16)
        return 78;
#else
    unsigned checkedWords = 0, checkedQueries = 0;
#endif
    VkPhysicalDeviceFeatures enabled{};
    enabled.pipelineStatisticsQuery = VK_TRUE;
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
    // The largest dispatch uses 37 * 256 * 4 bytes, leaving both guards intact.
    VkDescriptorBufferInfo info{buf, 4096, 40960};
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
    for (int op = 0; op < 3; ++op) {
        std::ifstream f(std::to_string(op) + ".spv", std::ios::binary | std::ios::ate);
        auto size = f.tellg();
        if (size <= 0 || size > 65536 || size % 4)
            return 87;
        std::vector<uint32_t> spv(size / 4);
        f.seekg(0);
        if (!f.read(reinterpret_cast<char *>(spv.data()), size))
            return 88;
        auto sm = init<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        sm.pCode = spv.data();
        sm.codeSize = size;
        VkShaderModule mod{};
        VK(vkCreateShaderModule(d, &sm, nullptr, &mod));
        for (uint32_t width : {15u, 16u, 17u, 32u, 64u, 256u}) {
            std::fprintf(stderr, "BEGIN op=%d width=%u\n", op, width);
            const uint32_t dims[2] = {width == 64 ? 8u : width, width == 64 ? 8u : 1u};
            const VkSpecializationMapEntry ent[] = {
                {0, 0, sizeof(uint32_t)}, {1, sizeof(uint32_t), sizeof(uint32_t)}};
            VkSpecializationInfo spec{2, ent, sizeof dims, dims};
            auto c =
                init<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
            c.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            c.stage.module = mod;
            c.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
            c.stage.pName = "main";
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
                vkCmdDispatch(cmd, 37, 1, 1);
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
                    if (!result[1] || result[0] != uint64_t(37) * width) {
                        std::fprintf(stderr, "BAD_COUNT expected=%u got=%llu available=%llu\n",
                                     width * 37, (unsigned long long)result[0],
                                     (unsigned long long)result[1]);
                        return 82;
                    }
                    ++checkedQueries;
                }
                for (uint32_t index = 0; index < bi.size / sizeof(*data); ++index) {
                    // Unsigned wrap puts the prefix guard outside the output range.
                    const uint32_t j = index - uint32_t(info.offset / sizeof(*data));
                    uint32_t expected = 0xa5a5a5a5;
                    if (j < 37 * width) {
                        const uint32_t local = j % width;
                        if (op == 0)
                            expected = j ^ 0x31ab0000u;
                        else if (op == 1)
                            // Consecutive subgroups on the two pinned implementations only.
                            expected = ((local / lanes + 1u) << 16) | j;
                        else
                            expected = (local + 1 == width ? j - local : j + 1) ^ 0x7bec0000u;
                    }
                    if (data[index] != expected) {
                        std::fprintf(stderr, "BAD_WORD index=%u expected=%u got=%u\n", index,
                                     expected, data[index]);
                        return 83;
                    }
                    ++checkedWords;
                }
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
    if (checkedWords != 589824 || checkedQueries != 18)
        return 84;
    std::printf("REFERENCE_PASS words=%u counts=%u lanes=%u\n", checkedWords, checkedQueries,
                lanes);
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
    std::puts("RECORD_PASS");
}
