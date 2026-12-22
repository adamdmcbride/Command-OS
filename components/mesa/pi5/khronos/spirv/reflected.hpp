// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <map>
#include <stdexcept>
#include <vector>
#include <vulkan/vulkan.h>
#include "module.hpp"
#ifdef COMMAND_SPIRV_REFLECT
#include <spirv_cross/spirv_cross.hpp>
#endif

// One object per pipeline. Preserve gaps in set numbers with empty layouts.
// No descriptor pool is needed for pipeline creation alone.
class Layout {
  VkDevice device;
  std::vector<VkDescriptorSetLayout> sets;
public:
  VkPipelineLayout handle = VK_NULL_HANDLE;
  explicit Layout(VkDevice d) : device(d) {}
  const std::vector<VkDescriptorSetLayout> &descriptors() const { return sets; }
  Layout(const Layout &) = delete;
  Layout &operator=(const Layout &) = delete;
  ~Layout() {
    if (handle) vkDestroyPipelineLayout(device, handle, nullptr);
    for (auto s : sets) vkDestroyDescriptorSetLayout(device, s, nullptr);
  }
  // Unsupported reflection shapes are skipped before touching Vulkan. A
  // Vulkan failure after a supported layout is identified is a test failure.
  const char *prepare(const Module &m, const VkPhysicalDeviceLimits &limits) {
    bool push = false;
    std::vector<std::map<uint32_t, VkDescriptorSetLayoutBinding>> plan;
    const auto stage = static_cast<VkShaderStageFlags>(1u << m.model);
    if (m.resources) {
#ifndef COMMAND_SPIRV_REFLECT
      (void)limits;
      return "reflection-required";
#else
      spirv_cross::Compiler c(m.words);
      auto resources = c.get_shader_resources(c.get_active_interface_variables());
      if (!resources.atomic_counters.empty() || !resources.acceleration_structures.empty() ||
          !resources.gl_plain_uniforms.empty() || !resources.shader_record_buffers.empty() ||
          !resources.tensors.empty() || !resources.subpass_inputs.empty()) return "unsupported-resource";
      if (resources.push_constant_buffers.size() > 1) return "multiple-push-blocks";
      for (const auto &r : resources.push_constant_buffers) {
        if (c.get_declared_struct_size(c.get_type(r.base_type_id)) > 128) return "large-push-block";
        push = true;
      }
      uint64_t total = 0;
      std::map<VkDescriptorType, uint64_t> used;
      auto add = [&](const auto &list, VkDescriptorType type) {
        for (const auto &r : list) {
          if (!c.has_decoration(r.id, spv::DecorationDescriptorSet) ||
              !c.has_decoration(r.id, spv::DecorationBinding)) return false;
          uint32_t set = c.get_decoration(r.id, spv::DecorationDescriptorSet);
          uint32_t binding = c.get_decoration(r.id, spv::DecorationBinding);
          if (set >= limits.maxBoundDescriptorSets || binding > 4095) return false;
          const auto &t = c.get_type(r.type_id);
          uint32_t count = 1;
          for (size_t i = 0; i < t.array.size(); ++i) {
            if (!t.array_size_literal[i] || !t.array[i] || count > limits.maxPerStageResources / t.array[i])
              return false;
            count *= t.array[i];
          }
          if ((type == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER || type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
              type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) && t.image.dim == spv::DimBuffer) return false;
          used[type] += count;
          total += count;
          if (set >= plan.size()) plan.resize(set+1);
          VkDescriptorSetLayoutBinding b{binding, type, count, stage, nullptr};
          if (!plan[set].emplace(binding, b).second) return false;
        }
        return true;
      };
      if (!add(resources.uniform_buffers, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) ||
          !add(resources.storage_buffers, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) ||
          !add(resources.storage_images, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) ||
          !add(resources.sampled_images, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER) ||
          !add(resources.separate_images, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) ||
          !add(resources.separate_samplers, VK_DESCRIPTOR_TYPE_SAMPLER)) return "unsupported-binding";
      const auto combined = used[VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER];
      if (total > limits.maxPerStageResources ||
          used[VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER] > std::min(limits.maxPerStageDescriptorUniformBuffers,limits.maxDescriptorSetUniformBuffers) ||
          used[VK_DESCRIPTOR_TYPE_STORAGE_BUFFER] > std::min(limits.maxPerStageDescriptorStorageBuffers,limits.maxDescriptorSetStorageBuffers) ||
          used[VK_DESCRIPTOR_TYPE_STORAGE_IMAGE] > std::min(limits.maxPerStageDescriptorStorageImages,limits.maxDescriptorSetStorageImages) ||
          used[VK_DESCRIPTOR_TYPE_SAMPLER]+combined > std::min(limits.maxPerStageDescriptorSamplers,limits.maxDescriptorSetSamplers) ||
          used[VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE]+combined > std::min(limits.maxPerStageDescriptorSampledImages,limits.maxDescriptorSetSampledImages))
        return "descriptor-limit";
#endif
    }
    sets.reserve(plan.size());
    for (const auto &set : plan) {
      std::vector<VkDescriptorSetLayoutBinding> bindings;
      for (const auto &b : set) bindings.push_back(b.second);
      VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
      ci.bindingCount = uint32_t(bindings.size());
      ci.pBindings = bindings.data();
      VkDescriptorSetLayout s;
      if (vkCreateDescriptorSetLayout(device, &ci, nullptr, &s) != VK_SUCCESS)
        throw std::runtime_error("descriptor-layout-failed");
      sets.push_back(s);
    }
    VkPushConstantRange range{stage,0,128};
    VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    ci.setLayoutCount = uint32_t(sets.size());
    ci.pSetLayouts = sets.data();
    ci.pushConstantRangeCount = push ? 1u : 0u;
    ci.pPushConstantRanges = push ? &range : nullptr;
    if (vkCreatePipelineLayout(device, &ci, nullptr, &handle) != VK_SUCCESS)
      throw std::runtime_error("pipeline-layout-failed");
    return nullptr;
  }
};
