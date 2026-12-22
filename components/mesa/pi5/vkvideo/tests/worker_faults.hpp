// SPDX-License-Identifier: BSD-2-Clause
// Only for temporary test builds. Never include in an installed provider.
#pragma once
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace codec_test {
inline const char *mode() {
  const char *s = std::getenv("CODEC_TEST_FAILURE");
  if (!s || !*s) std::_Exit(90);
  return s;
}
inline VkResult report(VkResult result) {
  std::fprintf(stderr, "TEST_INJECT %s %d\n", mode(), result);
  return result;
}

inline VKAPI_ATTR VkResult VKAPI_CALL wait(VkDevice, uint32_t n, const VkFence *p,
                                           VkBool32 all, uint64_t timeout) {
  if (n != 1 || !p || !p[0] || !all || timeout != 5000000000ull) std::_Exit(91);
  return report(std::strcmp(mode(), "timeout") == 0 ? VK_TIMEOUT : VK_ERROR_DEVICE_LOST);
}
inline VKAPI_ATTR VkResult VKAPI_CALL bind(VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize) {
  return report(VK_ERROR_OUT_OF_DEVICE_MEMORY);
}
inline VKAPI_ATTR VkResult VKAPI_CALL map(VkDevice, VkDeviceMemory, VkDeviceSize,
                                          VkDeviceSize, VkMemoryMapFlags, void **) {
  return report(VK_ERROR_MEMORY_MAP_FAILED);
}
inline VKAPI_ATTR VkResult VKAPI_CALL timestamps(VkDevice, VkQueryPool, uint32_t,
   uint32_t, size_t, void *, VkDeviceSize, VkQueryResultFlags flags) {
  if (flags != VK_QUERY_RESULT_64_BIT) std::_Exit(92);
  return report(VK_NOT_READY);
}
template<class Table> void inject(Table &f) {
  const char *s = mode();
  if (!std::strcmp(s, "bind")) f.vkBindBufferMemory = bind;
  else if (!std::strcmp(s, "map")) f.vkMapMemory = map;
  else if (!std::strcmp(s, "timeout") || !std::strcmp(s, "lost")) f.vkWaitForFences = wait;
  else if (!std::strcmp(s, "timestamps")) f.vkGetQueryPoolResults = timestamps;
  else std::_Exit(93);
}
}  // namespace codec_test
