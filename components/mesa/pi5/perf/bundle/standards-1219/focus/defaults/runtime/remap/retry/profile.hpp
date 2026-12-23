// SPDX-License-Identifier: MIT
#pragma once
#include <vulkan/vulkan.h>

// The reviewed 4 KiB-page test profile. These are not general Vulkan limits.
namespace transfer_profile {
constexpr bool requirements(unsigned index, const VkMemoryRequirements& r) {
   return index<2 && r.size==65792 && r.alignment==256 &&
          r.memoryTypeBits==(index==0 ? 4u : 5u);
}
constexpr bool imported(long page, VkDeviceSize alignment, uint32_t mask, VkDeviceSize bytes) {
   return page==4096 && alignment==4096 && mask==4 && bytes==69632;
}
}
