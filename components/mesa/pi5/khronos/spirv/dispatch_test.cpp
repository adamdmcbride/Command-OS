// SPDX-License-Identifier: MIT
// Software-only execution control for the two prevalidated layout_test.comp
// modules. Run layout_test first to independently assert each binding shape.
#include "reflected.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <exception>

static void check(VkResult rc, const char *what) {
  if (rc != VK_SUCCESS) {
    std::fprintf(stderr, "%s returned %d\n", what, rc);
    throw std::runtime_error("Vulkan failure");
  }
}
#define VK_CHECK(call) check((call), #call)

struct Device {
  VkInstance instance{};
  VkPhysicalDevice gpu{};
  VkPhysicalDeviceProperties props{};
  VkDevice dev{};
  VkQueue queue{};
  uint32_t family{};
  Device() = default;
  Device(const Device &) = delete;
  ~Device() {
    if (dev) vkDestroyDevice(dev, nullptr);
    if (instance) vkDestroyInstance(instance, nullptr);
  }
  void open() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ii.pApplicationInfo = &app;
    VK_CHECK(vkCreateInstance(&ii, nullptr, &instance));
    uint32_t n = 1;
    VK_CHECK(vkEnumeratePhysicalDevices(instance, &n, &gpu));
    if (n != 1) throw std::runtime_error("require one CPU ICD");
    vkGetPhysicalDeviceProperties(gpu, &props);
    if (props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU || props.apiVersion < app.apiVersion)
      throw std::runtime_error("require Vulkan 1.3 CPU device");
    std::printf("CPU %s\n", props.deviceName);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, families.data());
    while (family < n && !(families[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) ++family;
    if (family == n) throw std::runtime_error("missing compute family");
    float priority = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = family;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    VkPhysicalDeviceVulkan13Features features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceFeatures2 features2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features};
    vkGetPhysicalDeviceFeatures2(gpu, &features2);
    if (!features.maintenance4) throw std::runtime_error("LocalSizeId needs maintenance4");
    features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    features.maintenance4 = VK_TRUE;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features};
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    VK_CHECK(vkCreateDevice(gpu, &di, nullptr, &dev));
    vkGetDeviceQueue(dev, family, 0, &queue);
  }
};

struct Trial {
  static constexpr uint32_t stride = 256, result = 3 * stride, count = 16 * 17;
  static constexpr uint32_t bytes = result + count * 4 + stride;
  using Data = std::array<uint32_t, bytes / 4>;
  VkDevice dev;
  Layout layout;
  VkShaderModule shader{};
  VkPipeline pipeline{};
  VkDescriptorPool pool{};
  VkDescriptorSet sets[3]{};
  VkCommandPool commands{};
  VkCommandBuffer cmd{};
  VkFence fence{};
  VkBuffer buffer{};
  VkDeviceMemory memory{};
  void *mapped{};
  explicit Trial(VkDevice device) : dev(device), layout(dev) {}
  ~Trial() {
    if (mapped) vkUnmapMemory(dev, memory);
    vkDestroyFence(dev, fence, nullptr);
    vkDestroyCommandPool(dev, commands, nullptr);
    vkDestroyDescriptorPool(dev, pool, nullptr);
    vkDestroyPipeline(dev, pipeline, nullptr);
    vkDestroyShaderModule(dev, shader, nullptr);
    vkDestroyBuffer(dev, buffer, nullptr);
    vkFreeMemory(dev, memory, nullptr);
  }

  void prepare(const Device &ctx, const Module &module) {
    const auto &limits = ctx.props.limits;
    if (stride % limits.minUniformBufferOffsetAlignment || result % limits.minStorageBufferOffsetAlignment)
      throw std::runtime_error("incompatible alignment");
    if (auto reason = layout.prepare(module, limits)) throw std::runtime_error(reason);
    const auto &layouts = layout.descriptors();
    if (layouts.size() != 3) throw std::runtime_error("wrong set count");
    VkShaderModuleCreateInfo si{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    si.codeSize = module.words.size() * 4;
    si.pCode = module.words.data();
    VK_CHECK(vkCreateShaderModule(dev, &si, nullptr, &shader));
    VkComputePipelineCreateInfo pi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pi.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                VK_SHADER_STAGE_COMPUTE_BIT, shader, module.entry.c_str()};
    pi.layout = layout.handle;
    VK_CHECK(vkCreateComputePipelines(dev, {}, 1, &pi, nullptr, &pipeline));
    VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2},
                                    {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = 3;
    dp.poolSizeCount = 2;
    dp.pPoolSizes = sizes;
    VK_CHECK(vkCreateDescriptorPool(dev, &dp, nullptr, &pool));
    VkDescriptorSetAllocateInfo ds{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, pool, 3, layouts.data()};
    VK_CHECK(vkAllocateDescriptorSets(dev, &ds, sets));
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = bytes;
    bi.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VK_CHECK(vkCreateBuffer(dev, &bi, nullptr, &buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev, buffer, &req);
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(ctx.gpu, &props);
    uint32_t type = 0;
    while (type < props.memoryTypeCount && (!(req.memoryTypeBits & (1u << type)) ||
           !(props.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))) ++type;
    if (type == props.memoryTypeCount) throw std::runtime_error("missing host-visible memory");
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, type};
    VK_CHECK(vkAllocateMemory(dev, &ai, nullptr, &memory));
    VK_CHECK(vkBindBufferMemory(dev, buffer, memory, 0));
    VK_CHECK(vkMapMemory(dev, memory, 0, VK_WHOLE_SIZE, 0, &mapped));
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                               VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, ctx.family};
    VK_CHECK(vkCreateCommandPool(dev, &cp, nullptr, &commands));
    VkCommandBufferAllocateInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr,
                                   commands, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VK_CHECK(vkAllocateCommandBuffers(dev, &cb, &cmd));
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VK_CHECK(vkCreateFence(dev, &fi, nullptr, &fence));
  }

  void run(VkQueue queue, uint32_t i) {
    uint32_t first = (1 + i % 2) * stride, second = result - first;
    uint32_t mask = i % 3 ? 0x512ce8b9u * i : 0;
    Data initial, expected, actual;
    for (uint32_t j = 0; j < initial.size(); ++j) initial[j] = (i+1) * 0x35791u + j * 0x10307u;
    initial[first/4] = 0xfffffff0u - i;
    expected = initial;
    for (unsigned x = 0; x < count; ++x) {
      expected[result/4+x] = (initial[first/4] + x) ^ initial[second/4+1] ^ mask;
      initial[result/4+x] = ~expected[result/4+x];
    }
    std::memcpy(mapped, initial.data(), bytes);
    VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, memory, 0, VK_WHOLE_SIZE};
    VK_CHECK(vkFlushMappedMemoryRanges(dev, 1, &range));
    VK_CHECK(vkResetCommandBuffer(cmd, 0));
    VkDescriptorBufferInfo in[] = {{buffer, first, 16}, {buffer, second, 16}};
    VkDescriptorBufferInfo out{buffer, result, count*4};
    VkWriteDescriptorSet writes[] = {
      {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, sets[0], 3, 0, 2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, in},
      {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, sets[2], 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &out}
    };
    vkUpdateDescriptorSets(dev, 2, writes, 0, nullptr);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK_CHECK(vkBeginCommandBuffer(cmd, &begin));
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout.handle, 0, 3, sets, 0, nullptr);
    vkCmdPushConstants(cmd, layout.handle, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(mask), &mask);
    vkCmdDispatch(cmd, count/16, 1, 1);
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                         1, &barrier, 0, nullptr, 0, nullptr);
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    VK_CHECK(vkResetFences(dev, 1, &fence));
    VK_CHECK(vkQueueSubmit(queue, 1, &submit, fence));
    auto rc = vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull);
    if (rc != VK_SUCCESS) {
      std::fprintf(stderr, "fence failure %d, exiting with potentially pending work\n", rc);
      std::_Exit(2);
    }
    VK_CHECK(vkInvalidateMappedMemoryRanges(dev, 1, &range));
    std::memcpy(actual.data(), mapped, bytes);
    for (unsigned j = 0; j < actual.size(); ++j) {
      if (actual[j] != expected[j]) {
        std::fprintf(stderr, "round=%u word=%u expected=%08x actual=%08x\n", i, j, expected[j], actual[j]);
        throw std::runtime_error("readback mismatch");
      }
    }
  }
};

int main(int argc, char **argv) try {
  if (argc != 3) throw std::runtime_error("need sparse.spv optimized.spv");
  Module modules[2];
  for (int i = 0; i < 2; ++i) {
    auto &m = modules[i];
    if (!m.read(argv[i+1]) || m.model != 5 || !m.resources || m.entry != "main")
      throw std::runtime_error("expected compute fixture");
  }
  if (modules[0].words == modules[1].words) throw std::runtime_error("duplicate modules");
  Device ctx;
  ctx.open();
  for (auto &m : modules) {
    Trial trial(ctx.dev);
    trial.prepare(ctx, m);
    for (uint32_t i = 0; i < 16; ++i) trial.run(ctx.queue, i);
  }
  std::printf("PASS dispatches=32 results=%u protected=%u\n", Trial::count * 32,
              (Trial::bytes/4-Trial::count) * 32);
  return 0;
} catch (const std::exception &e) {
  std::fprintf(stderr, "FAIL %s\n", e.what());
  return 1;
}
