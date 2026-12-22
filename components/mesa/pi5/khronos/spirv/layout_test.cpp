// SPDX-License-Identifier: MIT
// Check the Vulkan calls independently of any driver's tolerance of an
// incomplete layout. Link SPIRV-Cross only. Arguments are layout_test.comp
// compiled to SPIR-V before and after spirv-opt -O.
#include "reflected.hpp"
#include <cassert>
#include <cstdio>

static uint32_t created, destroyed, layouts, released, stop;

static VkDescriptorSetLayout set_handle(uintptr_t i) {
  return reinterpret_cast<VkDescriptorSetLayout>(i + 1);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDescriptorSetLayout(
    VkDevice, const VkDescriptorSetLayoutCreateInfo *ci,
    const VkAllocationCallbacks *, VkDescriptorSetLayout *out) {
  assert(created < 3 && ci->bindingCount == (created == 1 ? 0 : 1));
  if (created != 1) {
    const auto &b = ci->pBindings[0];
    assert(b.stageFlags == VK_SHADER_STAGE_COMPUTE_BIT && !b.pImmutableSamplers);
    if (created == 0)
      assert(b.binding == 3 && b.descriptorCount == 2 && b.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
    else
      assert(b.binding == 1 && b.descriptorCount == 1 && b.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
  }
  if (created == stop) return VK_ERROR_OUT_OF_HOST_MEMORY;
  *out = set_handle(created++);
  return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroyDescriptorSetLayout(
    VkDevice, VkDescriptorSetLayout s, const VkAllocationCallbacks *) {
  assert(s == set_handle(destroyed));
  ++destroyed;
}
VKAPI_ATTR VkResult VKAPI_CALL vkCreatePipelineLayout(
    VkDevice, const VkPipelineLayoutCreateInfo *ci,
    const VkAllocationCallbacks *, VkPipelineLayout *out) {
  assert(created == 3 && ci->setLayoutCount == 3 && ci->pushConstantRangeCount == 1);
  for (unsigned i=0;i<3;++i) assert(ci->pSetLayouts[i] == set_handle(i));
  auto &p = ci->pPushConstantRanges[0];
  assert(!p.offset && p.size == 128 && p.stageFlags == VK_SHADER_STAGE_COMPUTE_BIT);
  if (stop == 3) return VK_ERROR_OUT_OF_HOST_MEMORY;
  ++layouts;
  *out = reinterpret_cast<VkPipelineLayout>(7);
  return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroyPipelineLayout(
    VkDevice, VkPipelineLayout p, const VkAllocationCallbacks *) {
  assert(p == reinterpret_cast<VkPipelineLayout>(7));
  ++released;
}

int main(int argc, char **argv) {
  assert(argc == 3);
  for (int arg = 1; arg < argc; ++arg) {
    Module m;
    assert(m.read(argv[arg]) && m.resources && m.model == 5);
    for (stop=0; stop<7; ++stop) {
      created = destroyed = layouts = released = 0;
      VkPhysicalDeviceLimits limits{};
      limits.maxBoundDescriptorSets = stop == 5 ? 2 : 3;
      limits.maxPerStageResources = 3;
      limits.maxPerStageDescriptorUniformBuffers = 2;
      limits.maxDescriptorSetUniformBuffers = stop == 6 ? 1 : 2;
      limits.maxPerStageDescriptorStorageBuffers = limits.maxDescriptorSetStorageBuffers = 1;
      try {
        Layout layout(nullptr);
        const auto skip = layout.prepare(m, limits);
        assert(stop >= 4 && bool(skip) == (stop > 4));
      } catch (const std::runtime_error &) {
        assert(stop < 4 && created == stop);
      }
      assert(created == destroyed && released == layouts && layouts == (stop == 4));
      assert(stop <= 4 || !created);
    }
  }
  std::puts("LAYOUT_PASS controls=14");
}
