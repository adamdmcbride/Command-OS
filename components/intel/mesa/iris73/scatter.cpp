// SPDX-License-Identifier: MIT
// Standalone HasVK region-boundary probe. It never changes or runs CTS.
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using U = uint32_t;
constexpr U prefix = 4096, span = 1u << 26, guard = 0xcafe7219u;
constexpr U lanes = 80;
constexpr U submissions = 64, dispatches = 128;
void require(bool condition, const std::string &why) {
    if (!condition) throw std::runtime_error(why);
}
#define VK(expr) do { auto result = (expr); require(result == VK_SUCCESS, \
    std::string(#expr) + " returned " + std::to_string(result)); } while (false)

U offset(U lane, U stride) {
    const U at[] = {prefix, prefix + span - 16 * stride, prefix + span,
                    prefix + 2 * span - 16 * stride, prefix + 2 * span};
    return at[lane % 5] + (lane / 5) * stride;
}

struct Buffer {
    VkBuffer handle{};
    VkDeviceMemory memory{};
    U *words{};
    U size{}, range{};
};
struct Probe {
    VkInstance instance{};
    VkPhysicalDevice gpu{};
    VkDevice device{};
    VkQueue queue{};
    U family{};
    VkDescriptorSetLayout setLayout{};
    VkDescriptorPool pool{};
    VkPipelineLayout layout{};
    VkShaderModule shader{};
    VkPipeline pipeline{};
    VkCommandPool commands{};
    VkDescriptorSet set{};
    Buffer in{}, out{};

    Probe() = default;
    Probe(const Probe &) = delete;
    Probe &operator=(const Probe &) = delete;
    ~Probe() {
        if (device) {
            vkDeviceWaitIdle(device);
            vkDestroyCommandPool(device, commands, nullptr);
            vkDestroyPipeline(device, pipeline, nullptr);
            vkDestroyShaderModule(device, shader, nullptr);
            vkDestroyPipelineLayout(device, layout, nullptr);
            vkDestroyDescriptorPool(device, pool, nullptr);
            vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
            for (Buffer *buf : {&out, &in}) {
                if (buf->words) vkUnmapMemory(device, buf->memory);
                vkDestroyBuffer(device, buf->handle, nullptr);
                vkFreeMemory(device, buf->memory, nullptr);
            }
            vkDestroyDevice(device, nullptr);
        }
        if (instance) vkDestroyInstance(instance, nullptr);
    }
    void setup() {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion = VK_API_VERSION_1_2;
        VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ic.pApplicationInfo = &app;
        VK(vkCreateInstance(&ic, nullptr, &instance));
        U count = 1;
        VK(vkEnumeratePhysicalDevices(instance, &count, &gpu));
        require(count == 1, "expected one device");
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(gpu, &props);
        require(props.vendorID == 0x8086 && props.deviceID == 0x0a2e, "expected Iris 5100");
        require(prefix % props.limits.minStorageBufferOffsetAlignment == 0, "offset alignment");
        std::printf("abi=%zu gpu=8086:0a2e maxStorageBufferRange=%u uuid=", sizeof(void *)*8,
                    props.limits.maxStorageBufferRange);
        for (auto c : props.pipelineCacheUUID) std::printf("%02x", c);
        std::puts("");
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, families.data());
        while (family < count && !(families[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) ++family;
        require(family < count, "no compute queue");
        const float priority = 1.0f;
        VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0,
                                  family, 1, &priority};
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        di.pQueueCreateInfos = &q;
        di.queueCreateInfoCount = 1;
        VK(vkCreateDevice(gpu, &di, nullptr, &device));
        vkGetDeviceQueue(device, family, 0, &queue);
    }
    void allocate(Buffer &b, U stride) {
        b.range = 2 * span + 16 * stride;
        b.size = prefix + b.range + prefix;
        VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bc.size = b.size;
        bc.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        VK(vkCreateBuffer(device, &bc, nullptr, &b.handle));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device, b.handle, &req);
        VkPhysicalDeviceMemoryProperties mem;
        vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
        constexpr auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        U index = 0;
        while (index < mem.memoryTypeCount &&
            (!(req.memoryTypeBits & (1u << index)) || (mem.memoryTypes[index].propertyFlags & flags) != flags))
            ++index;
        require(index < mem.memoryTypeCount, "no coherent memory type");
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, index};
        VK(vkAllocateMemory(device, &ai, nullptr, &b.memory));
        VK(vkBindBufferMemory(device, b.handle, b.memory, 0));
        void *ptr = nullptr;
        VK(vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, &ptr));
        b.words = static_cast<U *>(ptr);
        std::fill_n(b.words, b.size / 4, guard);
    }
    void build(const char *path) {
        std::ifstream f(path, std::ios::ate | std::ios::binary);
        auto n = f.tellg();
        require(n >= 20 && n <= 65536 && n % 4 == 0, "invalid module size");
        std::vector<U> code(n / 4);
        require(bool(f.seekg(0).read(reinterpret_cast<char *>(code.data()), n)), "SPIR-V read");
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sm.codeSize = code.size() * sizeof(U);
        sm.pCode = code.data();
        VK(vkCreateShaderModule(device, &sm, nullptr, &shader));
        VkDescriptorSetLayoutBinding bindings[2]{};
        for (U i = 0; i < 2; ++i)
            bindings[i] = {i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo sc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        sc.bindingCount = 2;
        sc.pBindings = bindings;
        VK(vkCreateDescriptorSetLayout(device, &sc, nullptr, &setLayout));
        VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        lc.setLayoutCount = 1;
        lc.pSetLayouts = &setLayout;
        VK(vkCreatePipelineLayout(device, &lc, nullptr, &layout));
        VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pc.layout = layout;
        pc.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,
                    VK_SHADER_STAGE_COMPUTE_BIT,shader,"main",nullptr};
        VK(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&pc,nullptr,&pipeline));
        VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};
        VkDescriptorPoolCreateInfo dc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dc.poolSizeCount = dc.maxSets = 1;
        dc.pPoolSizes = &ps;
        VK(vkCreateDescriptorPool(device,&dc,nullptr,&pool));
        VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,pool,1,&setLayout};
        VK(vkAllocateDescriptorSets(device,&sa,&set));
        VkDescriptorBufferInfo infos[] = {{in.handle,prefix,in.range},{out.handle,prefix,out.range}};
        VkWriteDescriptorSet writes[2]{};
        for (U i = 0; i < 2; ++i)
            writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,i,0,1,
                         VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,nullptr,&infos[i],nullptr};
        vkUpdateDescriptorSets(device,2,writes,0,nullptr);
    }
    void run() {
        std::array<U, lanes> expected{};
        for (U i = 0; i < lanes; ++i) {
            auto *v = in.words + offset(i, 16) / 4;
            v[0] = 0x1234u + i * 37;
            v[1] = offset(i,16);
            v[2] = 0x9000u - i;
            v[3] = 0x50000000u + i * 113;
            expected[i] = (v[0] ^ v[1]) + (v[2] ^ v[3]) + i;
            require(expected[i] != guard, "sentinel collision");
        }
        VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,nullptr,0,family};
        VK(vkCreateCommandPool(device,&ci,nullptr,&commands));
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,nullptr,commands,
                                       VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
        VkCommandBuffer cb;
        VK(vkAllocateCommandBuffers(device,&ai,&cb));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(cb,&bi));
        vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
        // Keep the dispatches long enough for the i915 activity monitor.
        // Order WAW accesses between dispatches, including resubmission.
        VkMemoryBarrier again{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,
                              VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_WRITE_BIT};
        for (U i = 0; i < dispatches; ++i) {
            vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                 0,1,&again,0,nullptr,0,nullptr);
            vkCmdDispatch(cb,1,1,1);
        }
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,
                                VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                             0,1,&barrier,0,nullptr,0,nullptr);
        VK(vkEndCommandBuffer(cb));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cb;
        for (U i = 0; i < submissions; ++i) {
            VK(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
            VK(vkQueueWaitIdle(queue));
        }
        for (U i = 0; i < lanes; ++i) {
            auto &word = out.words[offset(i,4)/4];
            require(word == expected[i], "wrong lane " + std::to_string(i) + " observed " + std::to_string(word));
            word = guard;
        }
        for (U i = 0; i < out.size/4; ++i)
            if (out.words[i] != guard)
                throw std::runtime_error("unexpected write at " + std::to_string(4*i));
        std::printf("PASS lanes=%u stride_in=16 stride_out=4 offset=%u checked_words=%u dispatches=%u\n",
                    lanes,prefix,out.size/4,submissions*dispatches);
    }
};
} // namespace
int main(int argc, char **argv) try {
    require(argc==2, "usage: scatter scatter.spv");
    Probe probe;
    probe.setup();
    probe.allocate(probe.in,16);
    probe.allocate(probe.out,4);
    probe.build(argv[1]);
    probe.run();
} catch(const std::exception &e) {
    std::fprintf(stderr, "FAIL %s\n",e.what());
    return 1;
}
