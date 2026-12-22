// SPDX-License-Identifier: MIT
#include "anv_hsw_residency.hpp"
#include <cstring>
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
void require(bool condition, const std::string &why) {
    if (!condition) throw std::runtime_error(why);
}
#define VK(expr) do { auto result = (expr); require(result == VK_SUCCESS, \
    std::string(#expr) + " returned " + std::to_string(result)); } while (false)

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
    VkCommandBuffer cb{};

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
        require(props.limits.maxStorageBufferRange >= input, "small storage range");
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
        const char *ext = VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME;
        di.enabledExtensionCount = 1;
        di.ppEnabledExtensionNames = &ext;
        VK(vkCreateDevice(gpu, &di, nullptr, &device));
        vkGetDeviceQueue(device, family, 0, &queue);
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

        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                                   VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family};
        VK(vkCreateCommandPool(device, &pi, nullptr, &commands));
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                       nullptr,commands,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
        VK(vkAllocateCommandBuffers(device,&ai,&cb));
    }

    using Pair = hsw::ResidentSet<2>;
    static constexpr U count = 1u << 20, blocks = 1024;
    static constexpr U input = count*16, output = count*4;
    static constexpr uint64_t inputSize = uint64_t(input)*blocks;
    static constexpr uint64_t outputSize = uint64_t(output)*blocks;

    void pin(Pair &pages, U block) {
        VK(pages.pin(0, uint64_t(block)*input, input));
        VK(pages.pin(1, uint64_t(block)*output, output));
        require(pages.used()==input+output, "resident accounting");
    }
    static void release(Pair &pages) {
        require(!pages.evict(1) && !pages.evict(0) && !pages.used(), "evict");
    }
    void dispatch(Pair &pages, U block) {
        auto *src = static_cast<U *>(pages.host(0));
        for (U i = 0; i < count; ++i) {
            const U id = block*count + i;
            src[4*i] = id;
            src[4*i+1] = id*37 + 17;
            src[4*i+2] = id ^ 0x6daae1b3u;
            src[4*i+3] = 0x91407d31u - id;
        }
        std::memset(pages.host(1), 0xff, output);
        VkDescriptorBufferInfo infos[] = {{pages.buffer(0),0,input},{pages.buffer(1),0,output}};
        VkWriteDescriptorSet writes[2]{};
        for (U i=0; i<2; ++i)
            writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,i,0,1,
                         VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,nullptr,&infos[i],nullptr};
        vkUpdateDescriptorSets(device,2,writes,0,nullptr);
        VK(vkResetCommandBuffer(cb,0));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(cb,&bi));
        vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
        vkCmdDispatch(cb,count/128,1,1);
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,
                                VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                             0,1,&barrier,0,nullptr,0,nullptr);
        VK(vkEndCommandBuffer(cb));
        VK(pages.submit(queue,cb));
        require(!pages.host(1) && pages.evict(1)==EBUSY &&
                pages.discard(0,0,input)==EBUSY &&
                pages.pin(0,0,input)==VK_NOT_READY,"unfenced reuse");
        VK(pages.wait(10000000000ULL));
    }

    void verify(Pair &pages, U block) {
        const auto *src = static_cast<const U *>(pages.host(0));
        const auto *dst = static_cast<const U *>(pages.host(1));
        for (U i = 0; i < count; ++i) {
            const U id = block*count + i;
            const U expect = ((id ^ (id*37 + 17)) +
                              ((id ^ 0x6daae1b3u) ^ (0x91407d31u - id))) & 0x7fffffffu;
            if (src[4*i]!=id || dst[i]!=expect)
                throw std::runtime_error("bad readback at index "+std::to_string(id));
        }
    }
    void run(bool all) {
        Pair pages(gpu,device,input+output);
        require(!pages.open(0,inputSize,input) && !pages.open(1,outputSize,output),"sparse stores");
        require(pages.pin(0,0,input+output+4096)==VK_ERROR_OUT_OF_DEVICE_MEMORY &&
                pages.pin(0,inputSize,input)==VK_ERROR_MEMORY_MAP_FAILED &&
                !pages.used(),"range or budget violation");
        // Keep divergent high offsets live in the same backing. Retrieve in
        // reverse order after unmapping, to catch wrap and stale writes.
        const U probes[] = {0,255,256,512,768,1023};
        for (U block : probes) {
            pin(pages, block);
            dispatch(pages, block);
            release(pages);
        }
        for (auto it=std::rbegin(probes); it!=std::rend(probes); ++it) {
            pin(pages,*it);
            verify(pages,*it);
            release(pages);
        }
        std::printf("reloaded=6 last_input_byte=%llu last_output_byte=%llu budget=%u\n",
                    (unsigned long long)inputSize-1,(unsigned long long)outputSize-1,input+output);
        if (all) {
            for (U i=0; i<blocks; ++i) {
                const U block = (i*513u) % blocks;
                pin(pages, block);
                dispatch(pages,block);
                verify(pages,block);
                release(pages);
                require(!pages.discard(0,uint64_t(block)*input,input) &&
                        !pages.discard(1,uint64_t(block)*output,output),"decommit");
                if ((i+1)%128==0) {
                    std::printf("verified_windows=%u\n",i+1);
                    std::fflush(stdout);
                }
            }
            pin(pages,blocks-1);
            for (U j=0;j<count;++j)
                require_zero(static_cast<const U *>(pages.host(1))[j]);
            release(pages);
        }
        std::printf("PASS residency abi=%zu full=%d checked=%llu resident=0\n",
                    sizeof(void*)*8,int(all),uint64_t(all ? blocks : 6)*count*1ull);
    }
    static void require_zero(U value) {
        if (value) throw std::runtime_error("decommitted range retained data");
    }
};
} // namespace
int main(int argc,char **argv) try {
    require(argc==3 && (std::string(argv[2])=="full" || std::string(argv[2])=="sample"),
            "usage: windows windows.spv [sample|full]");
    Probe probe;
    probe.setup();
    probe.build(argv[1]);
    probe.run(std::string(argv[2])=="full");
} catch (const std::exception &e) {
    std::fprintf(stderr,"FAIL %s\n",e.what());
    return 1;
}
