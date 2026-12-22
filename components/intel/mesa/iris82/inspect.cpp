// Compile only. No buffers, descriptor writes, command buffers or submissions.
#include "anv_hsw_dispatch.hpp"
#include <dlfcn.h>
#include <cstdlib>
#include <vulkan/vulkan.h>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void check(VkResult rc, const char *object) {
    if (rc != VK_SUCCESS)
        throw std::runtime_error(std::string(object) + " returned " + std::to_string(rc));
}

struct Context {
    VkPhysicalDevice gpu{};
    VkInstance instance{};
    VkDevice device{};
    VkDescriptorSetLayout set{};
    VkPipelineLayout layout{};
    Context() = default;
    Context(const Context &) = delete;
    Context &operator=(const Context &) = delete;
    ~Context() {
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (set) vkDestroyDescriptorSetLayout(device, set, nullptr);
        if (device) vkDestroyDevice(device, nullptr);
        if (instance) vkDestroyInstance(instance, nullptr);
    }

    void init() {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion = VK_API_VERSION_1_2;
        VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ic.pApplicationInfo = &app;
        check(vkCreateInstance(&ic, nullptr, &instance), "instance");
        uint32_t n = 1;
        check(vkEnumeratePhysicalDevices(instance, &n, &gpu), "physical device");
        if (n != 1) throw std::runtime_error("one physical device required");
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(gpu, &props);
        if (props.vendorID != 0x8086 || props.deviceID != 0x0a2e)
            throw std::runtime_error("Iris 5100 required");
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, nullptr);
        std::vector<VkQueueFamilyProperties> queues(n);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, queues.data());
        uint32_t family = 0;
        while (family < n && !(queues[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) ++family;
        if (family == n) throw std::runtime_error("compute queue required");

        VkPhysicalDeviceOpacityMicromapFeaturesEXT mm{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT};
        VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, &mm};
        VkPhysicalDeviceAccelerationStructureFeaturesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &rq};
        VkPhysicalDeviceVulkan12Features core{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &as};
        core.bufferDeviceAddress = as.accelerationStructure = rq.rayQuery = mm.micromap = VK_TRUE;
        const char *extensions[] = {VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
            VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME,
            VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME};
        const float priority = 1.0f;
        VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family, 1, &priority};
        VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &core};
        dc.queueCreateInfoCount = 1;
        dc.pQueueCreateInfos = &q;
        dc.enabledExtensionCount = 4;
        dc.ppEnabledExtensionNames = extensions;
        check(vkCreateDevice(gpu, &dc, nullptr, &device), "device");
        const VkDescriptorSetLayoutBinding bindings[] = {
            {0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_ALL, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL, nullptr},
            {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL, nullptr}};
        VkDescriptorSetLayoutCreateInfo sc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        sc.bindingCount = 3;
        sc.pBindings = bindings;
        check(vkCreateDescriptorSetLayout(device, &sc, nullptr, &set), "descriptor set layout");
        VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        lc.setLayoutCount = 1;
        lc.pSetLayouts = &set;
        check(vkCreatePipelineLayout(device, &lc, nullptr, &layout), "pipeline layout");
        std::printf("abi=%zu gpu=%04x:%04x\n", sizeof(void *) * 8, props.vendorID, props.deviceID);
    }

    void compile(const char *path) const {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        auto len = input.tellg();
        if (len < 20 || len > 65536 || len % 4) throw std::runtime_error("invalid shader size");
        std::vector<uint32_t> code(len / 4);
        if (!input.seekg(0).read(reinterpret_cast<char *>(code.data()), len) || code[0] != 0x07230203)
            throw std::runtime_error("invalid module");
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sm.codeSize = code.size() * sizeof(uint32_t);
        sm.pCode = code.data();
        VkShaderModule shader{};
        check(vkCreateShaderModule(device, &sm, nullptr, &shader), "module");
        void *lib=dlopen(std::getenv("GRID82"),RTLD_NOLOAD|RTLD_NOW);
        if (!lib) throw std::runtime_error("driver");
        auto run=reinterpret_cast<hsw::Run>(dlsym(lib,"hasvkDispatch82"));
        if (!run) throw std::runtime_error("entry");
        hsw::Dispatch j{vkGetInstanceProcAddr,instance,gpu,device};
        j.module=shader;
        hsw::Report r{};
        j.lanes=512;
        if (!run(&j,&r) || r.submissions || r.limit) throw std::runtime_error("mismatch");
        j.lanes=1024;
        if (std::getenv("REJECT_GRID")) {
           if (run(&j,&r)==VK_SUCCESS || r.limit || r.submissions)
              throw std::runtime_error("unsafe grid accepted");
           std::printf("REJECT %s submits=0\n",path);
           vkDestroyShaderModule(device,shader,nullptr);
           dlclose(lib);
           return;
        }
        check(run(&j,&r),"NIR proof");
        if (r.submissions || !r.limit) throw std::runtime_error("unexpected result");
        std::printf("PASS words=%zu lanes=1024 limit=%u rejected=512 submits=0\n",code.size(),r.limit);
        vkDestroyShaderModule(device,shader,nullptr);
        dlclose(lib);
    }
};
} // namespace

int main(int argc, char **argv) try {
    if (argc < 2) throw std::runtime_error("usage: pipeline 13.spv 14.spv 15.spv");
    Context context;
    context.init();
    for (int i = 1; i < argc; ++i) context.compile(argv[i]);
} catch (const std::exception &e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
