// SPDX-License-Identifier: MIT
// Unit test only. Link this file alone, without the Vulkan loader. The
// Linux mappings and residency code are real, all Vulkan calls are stubs.
#include "anv_hsw_residency.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
enum class Fault {
  none, missing, incompatible, buffer, size, query, type, allocation, bind,
  fence, submit, timeout, reset, lost
};
Fault fault;
bool bufferLive, imported, fenceLive, pending;
unsigned idleCount;
uint32_t *data;
constexpr size_t page = 4096;
constexpr uint64_t off = (16ull << 30) - page;

void check(bool condition, unsigned where) {
  if (!condition) {
    std::fprintf(stderr, "line %u fault %d\n", where, int(fault));
    std::abort();
  }
}
#define CHECK(x) check((x), __LINE__)
template <class T> T handle() { return T(1); }

VkResult query(VkDevice, VkExternalMemoryHandleTypeFlagBits, const void *,
               VkMemoryHostPointerPropertiesEXT *p) {
  p->memoryTypeBits = fault == Fault::type ? 2 : 1;
  return fault == Fault::query ? VK_ERROR_INVALID_EXTERNAL_HANDLE : VK_SUCCESS;
}
} // namespace

PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice, const char *key) {
  CHECK(!std::strcmp(key, "vkGetMemoryHostPointerPropertiesEXT"));
  return fault == Fault::missing ? nullptr :
         reinterpret_cast<PFN_vkVoidFunction>(query);
}
void vkGetPhysicalDeviceProperties2(VkPhysicalDevice, VkPhysicalDeviceProperties2 *p) {
  auto *h = static_cast<VkPhysicalDeviceExternalMemoryHostPropertiesEXT *>(p->pNext);
  h->minImportedHostPointerAlignment = page;
  p->properties.limits.maxStorageBufferRange = page;
}
void vkGetPhysicalDeviceExternalBufferProperties(
    VkPhysicalDevice, const VkPhysicalDeviceExternalBufferInfo *,
    VkExternalBufferProperties *p) {
  p->externalMemoryProperties.externalMemoryFeatures =
      fault == Fault::incompatible ? 0 : VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT;
}
void vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice, VkPhysicalDeviceMemoryProperties *p) {
  p->memoryTypeCount = 1;
  p->memoryTypes[0].propertyFlags =
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
}
VkResult vkCreateBuffer(VkDevice, const VkBufferCreateInfo *p,
                        const VkAllocationCallbacks *, VkBuffer *out) {
  CHECK(!bufferLive && p->size == page);
  *out = handle<VkBuffer>();
  if (fault == Fault::buffer) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
  bufferLive = true;
  return VK_SUCCESS;
}
void vkGetBufferMemoryRequirements(VkDevice, VkBuffer, VkMemoryRequirements *r) {
  r->size = fault == Fault::size ? page * 2 : page;
  r->memoryTypeBits = 1;
}
VkResult vkAllocateMemory(VkDevice, const VkMemoryAllocateInfo *p,
                          const VkAllocationCallbacks *, VkDeviceMemory *out) {
  CHECK(bufferLive && !imported && p->allocationSize == page);
  *out = handle<VkDeviceMemory>();
  if (fault == Fault::allocation) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
  auto *src = static_cast<const VkImportMemoryHostPointerInfoEXT *>(p->pNext);
  data = static_cast<uint32_t *>(src->pHostPointer);
  CHECK(data && src->handleType == VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT);
  imported = true;
  return VK_SUCCESS;
}
VkResult vkBindBufferMemory(VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize) {
  return fault == Fault::bind ? VK_ERROR_OUT_OF_DEVICE_MEMORY : VK_SUCCESS;
}
void vkDestroyBuffer(VkDevice, VkBuffer, const VkAllocationCallbacks *) {
  CHECK(!pending && bufferLive);
  bufferLive = false;
}
void vkFreeMemory(VkDevice, VkDeviceMemory, const VkAllocationCallbacks *) {
  CHECK(!pending && !bufferLive && imported);
  // The final store access must still be valid until the import is freed.
  *data = 42;
  imported = false;
}
VkResult vkCreateFence(VkDevice, const VkFenceCreateInfo *,
                       const VkAllocationCallbacks *, VkFence *out) {
  *out = handle<VkFence>();
  if (fault == Fault::fence) return VK_ERROR_OUT_OF_HOST_MEMORY;
  CHECK(!fenceLive);
  fenceLive = true;
  return VK_SUCCESS;
}
VkResult vkQueueSubmit(VkQueue, uint32_t, const VkSubmitInfo *, VkFence) {
  CHECK(!pending && imported && bufferLive && fenceLive);
  if (fault == Fault::submit) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
  pending = true;
  return VK_SUCCESS;
}
VkResult vkResetFences(VkDevice, uint32_t, const VkFence *) {
  CHECK(!pending && fenceLive);
  return fault == Fault::reset ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_SUCCESS;
}
VkResult vkWaitForFences(VkDevice, uint32_t, const VkFence *, VkBool32, uint64_t) {
  CHECK(pending && imported && bufferLive && fenceLive);
  if (fault == Fault::timeout) return VK_TIMEOUT;
  if (fault == Fault::lost) return VK_ERROR_DEVICE_LOST;
  pending = false;
  return VK_SUCCESS;
}
VkResult vkDeviceWaitIdle(VkDevice) {
  CHECK(pending && fault == Fault::lost);
  pending = false;
  ++idleCount;
  return VK_ERROR_DEVICE_LOST;
}
void vkDestroyFence(VkDevice, VkFence, const VkAllocationCallbacks *) {
  CHECK(!pending && fenceLive);
  fenceLive = false;
}

int main() {
  {
    hsw::ResidentSet<1> pages(nullptr, nullptr, page);
    CHECK(!pages.open(0, off+page, page));
    for (Fault f : {Fault::missing, Fault::incompatible, Fault::buffer,
                    Fault::size, Fault::query, Fault::type,
                    Fault::allocation, Fault::bind}) {
      fault = f;
      CHECK(pages.pin(0, off, page) < 0);
      CHECK(!pages.used() && !pages.host(0) && !pages.buffer(0));
      CHECK(!bufferLive && !imported);
      CHECK(pages.submit(nullptr, nullptr) == VK_NOT_READY);
      fault = Fault::none;
      CHECK(pages.pin(0, off, page) == VK_SUCCESS && pages.used() == page);
      CHECK(!pages.evict(0) && !pages.used());
    }
    CHECK(pages.pin(0, off, page) == VK_SUCCESS && *data == 42);
    for (Fault f : {Fault::fence, Fault::submit, Fault::reset}) {
      fault = f;
      CHECK(pages.submit(nullptr, nullptr) < 0 && !pending);
      CHECK(pages.host(0) && pages.used() == page);
    }
    fault = Fault::none;
    CHECK(pages.submit(nullptr, nullptr) == VK_SUCCESS);
    fault = Fault::timeout;
    CHECK(pages.wait(0) == VK_TIMEOUT && !pages.host(0));
    CHECK(pages.evict(0) == EBUSY && pages.discard(0, off, page) == EBUSY);
    CHECK(pages.submit(nullptr, nullptr) == VK_NOT_READY);
    fault = Fault::none;
    CHECK(pages.wait(1) == VK_SUCCESS && pages.host(0));
    CHECK(pages.submit(nullptr, nullptr) == VK_SUCCESS);
    fault = Fault::lost;
  }
  CHECK(idleCount == 1 && !pending && !bufferLive && !imported && !fenceLive);
  std::printf("PASS simulated abi=%zu pin_failures=8 submit_failures=3 timeout=1 lost=1\n",
              sizeof(void *) * 8);
}
