// SPDX-License-Identifier: BSD-2-Clause
// ARM64 Linux, mocked Vulkan entry points only. No Vulkan library or GPU.
#include "av1vk.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <type_traits>

namespace {
using av1vk::MemType;
#define CHECK(expr) do { if (!(expr)) { \
  std::fprintf(stderr, "FAIL line=%d check=%s events=%s\n", __LINE__, #expr, events.c_str()); \
  std::exit(1); } } while (0)
std::string events;
constexpr auto local = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
constexpr auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
constexpr auto coherent = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
constexpr auto cached = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
constexpr VkMemoryPropertyFlags flags[] = {local, host|coherent|cached|local, host|coherent, host|cached};
constexpr uint32_t allowed = 0xf;
uint32_t bits = allowed, selected;
enum class Fault { None, Allocate, Bind, Map, Pool, Command, Begin, End, Fence, Submit };
Fault fault;
unsigned cases, live_buffers, live_memory, live_maps;
std::array<std::array<unsigned char, 65536>, 4> storage;
using Alloc = const VkAllocationCallbacks *;

template<class T> T handle(uintptr_t i) {
  if constexpr (std::is_pointer_v<T>) return reinterpret_cast<T>(i);
  else return static_cast<T>(i);
}
void properties(VkPhysicalDevice, VkPhysicalDeviceProperties *p) {
  *p = {};
  p->limits.maxUniformBufferRange = 65536;
  p->limits.maxStorageBufferRange = 1u << 27;
  p->limits.nonCoherentAtomSize = 64;
}
void memory(VkPhysicalDevice, VkPhysicalDeviceMemoryProperties *p) {
  *p = {};
  p->memoryTypeCount = 4;
  for (unsigned i = 0; i < 4; ++i) p->memoryTypes[i].propertyFlags = flags[i];
}
VkResult cache(VkDevice, const VkPipelineCacheCreateInfo *, Alloc, VkPipelineCache *) {
  return VK_ERROR_OUT_OF_HOST_MEMORY;  // optional cache
}
VkResult create(VkDevice, const VkBufferCreateInfo *bi, Alloc, VkBuffer *out) {
  CHECK(bi->size <= storage[0].size() && live_buffers < 3);
  events += 'C';
  *out = handle<VkBuffer>(++live_buffers);
  return VK_SUCCESS;
}
void requirements(VkDevice, VkBuffer b, VkMemoryRequirements *req) {
  CHECK(b == handle<VkBuffer>(live_buffers));
  *req = {65536, 256, bits};
}
VkResult allocate(VkDevice, const VkMemoryAllocateInfo *ai, Alloc, VkDeviceMemory *out) {
  events += 'A';
  selected = ai->memoryTypeIndex;
  CHECK(selected < 4 && (bits & (1u << selected)) && ai->allocationSize == 65536);
  if (fault == Fault::Allocate) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
  *out = handle<VkDeviceMemory>(++live_memory);
  return VK_SUCCESS;
}
VkResult bind(VkDevice, VkBuffer b, VkDeviceMemory m, VkDeviceSize offset) {
  events += 'B';
  CHECK(b == handle<VkBuffer>(live_buffers) && m == handle<VkDeviceMemory>(live_memory) && offset == 0);
  return fault == Fault::Bind ? VK_ERROR_OUT_OF_DEVICE_MEMORY : VK_SUCCESS;
}
VkResult map(VkDevice, VkDeviceMemory m, VkDeviceSize off, VkDeviceSize size, VkMemoryMapFlags, void **p) {
  events += 'M';
  CHECK(m == handle<VkDeviceMemory>(live_memory) && off == 0 && size == VK_WHOLE_SIZE);
  CHECK(flags[selected] & host);
  if (fault == Fault::Map) return VK_ERROR_MEMORY_MAP_FAILED;
  ++live_maps;
  storage.at(live_memory).fill(0xee);
  *p = storage.at(live_memory).data();
  return VK_SUCCESS;
}
VkDeviceSize expected_start = 0, expected_bytes = VK_WHOLE_SIZE;
VkResult flush(VkDevice, uint32_t count, const VkMappedMemoryRange *r) {
  events += 'F';
  CHECK(count == 1 && r->offset == expected_start && r->size == expected_bytes &&
        r->memory == handle<VkDeviceMemory>(live_memory));
  return VK_SUCCESS;
}
void unmap(VkDevice, VkDeviceMemory m) {
  events += 'U';
  CHECK(live_maps && m == handle<VkDeviceMemory>(live_memory));
  --live_maps;
}
void destroy(VkDevice, VkBuffer b, Alloc) {
  events += 'D';
  CHECK(live_buffers && b == handle<VkBuffer>(live_buffers));
  --live_buffers;
}
void release(VkDevice, VkDeviceMemory m, Alloc) {
  events += 'R';
  CHECK(m == handle<VkDeviceMemory>(live_memory) && live_memory == live_buffers+1);
  --live_memory;
}
bool transfers = false;
VkResult pool(VkDevice, const VkCommandPoolCreateInfo *, Alloc, VkCommandPool *p) {
  events += 'P';
  if (!transfers || fault == Fault::Pool) return VK_ERROR_OUT_OF_HOST_MEMORY;
  *p = handle<VkCommandPool>(10);
  return VK_SUCCESS;
}
void freePool(VkDevice, VkCommandPool p, Alloc) {
  CHECK(p == handle<VkCommandPool>(10));
  events += 'p';
}
VkResult commands(VkDevice, const VkCommandBufferAllocateInfo *i, VkCommandBuffer *cb) {
  events += 'Q';
  CHECK(i->commandBufferCount == 1 && i->commandPool == handle<VkCommandPool>(10));
  if (fault == Fault::Command) return VK_ERROR_OUT_OF_HOST_MEMORY;
  *cb = handle<VkCommandBuffer>(11);
  return VK_SUCCESS;
}
VkResult begin(VkCommandBuffer cb, const VkCommandBufferBeginInfo *i) {
  CHECK(cb == handle<VkCommandBuffer>(11) && i->flags == VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);
  events += 'I';
  return fault == Fault::Begin ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_SUCCESS;
}
void fill(VkCommandBuffer cb, VkBuffer b, VkDeviceSize off, VkDeviceSize len, uint32_t value) {
  CHECK(cb == handle<VkCommandBuffer>(11) && b == handle<VkBuffer>(2));
  CHECK(!off && !value && len == VK_WHOLE_SIZE);
  events += 'Z';
}
void barrier(VkCommandBuffer, VkPipelineStageFlags src, VkPipelineStageFlags dst,
             VkDependencyFlags, uint32_t n, const VkMemoryBarrier *b, uint32_t,
             const VkBufferMemoryBarrier *, uint32_t, const VkImageMemoryBarrier *) {
  CHECK(n == 1 && src == VK_PIPELINE_STAGE_TRANSFER_BIT && dst == VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
  CHECK(b->srcAccessMask == VK_ACCESS_TRANSFER_WRITE_BIT &&
        b->dstAccessMask == (VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT));
  events += 'V';
}
VkResult end(VkCommandBuffer) {
  events += 'E';
  return fault == Fault::End ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_SUCCESS;
}
VkResult fence(VkDevice, const VkFenceCreateInfo *, Alloc, VkFence *out) {
  events += 'T';
  if (fault == Fault::Fence) return VK_ERROR_OUT_OF_HOST_MEMORY;
  *out = handle<VkFence>(12);
  return VK_SUCCESS;
}
VkResult submit(VkQueue, uint32_t count, const VkSubmitInfo *s, VkFence f) {
  CHECK(count == 1 && s->commandBufferCount == 1 &&
        s->pCommandBuffers[0] == handle<VkCommandBuffer>(11) && f == handle<VkFence>(12));
  events += 'S';
  return fault == Fault::Submit ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_SUCCESS;
}
VkResult wait(VkDevice, uint32_t n, const VkFence *f, VkBool32 all, uint64_t timeout) {
  CHECK(n == 1 && all && *f == handle<VkFence>(12) && timeout == 5000000000ull);
  events += 'W';
  return VK_SUCCESS;
}
void freeFence(VkDevice, VkFence f, Alloc) {
  CHECK(f == handle<VkFence>(12));
  events += 't';
}
void unused() { CHECK(false); }
#define PROC(name, fn) if (std::strcmp(s, #name) == 0) \
  return reinterpret_cast<PFN_vkVoidFunction>(static_cast<PFN_##name>(fn))
PFN_vkVoidFunction device(VkDevice, const char *s) {
  PROC(vkCreatePipelineCache, cache);
  PROC(vkCreateBuffer, create);
  PROC(vkGetBufferMemoryRequirements, requirements);
  PROC(vkAllocateMemory, allocate);
  PROC(vkBindBufferMemory, bind);
  PROC(vkMapMemory, map);
  PROC(vkFlushMappedMemoryRanges, flush);
  PROC(vkInvalidateMappedMemoryRanges, flush);
  PROC(vkUnmapMemory, unmap);
  PROC(vkDestroyBuffer, destroy);
  PROC(vkFreeMemory, release);
  PROC(vkCreateCommandPool, pool);
  PROC(vkDestroyCommandPool, freePool);
  PROC(vkAllocateCommandBuffers, commands);
  PROC(vkBeginCommandBuffer, begin);
  PROC(vkCmdFillBuffer, fill);
  PROC(vkCmdPipelineBarrier, barrier);
  PROC(vkEndCommandBuffer, end);
  PROC(vkCreateFence, fence);
  PROC(vkQueueSubmit, submit);
  PROC(vkWaitForFences, wait);
  PROC(vkDestroyFence, freeFence);
  return unused;
}
PFN_vkVoidFunction instance(VkInstance, const char *s) {
  PROC(vkGetDeviceProcAddr, device);
  PROC(vkGetPhysicalDeviceProperties, properties);
  PROC(vkGetPhysicalDeviceMemoryProperties, memory);
  return nullptr;
}
#undef PROC
void trial(uint32_t mask, Fault failure = Fault::None) {
  events.clear();
  bits = mask;
  selected = UINT32_MAX;
  fault = failure;
  ++cases;
}
void alive(unsigned n) {
  CHECK(live_buffers == n && live_memory == n && live_maps == n);
}
} // namespace

int main(int argc, char **argv) {
  if (argc != 2 || (std::strcmp(argv[1], "original") && std::strcmp(argv[1], "fixed"))) return 2;
  const bool fixed = !std::strcmp(argv[1], "fixed");
  if (fixed) expected_bytes = 512;
  av1vk::DeviceCreateInfo ci{};
  ci.device = handle<VkDevice>(1);
  ci.queue = handle<VkQueue>(1);
  ci.get_instance_proc_addr = instance;
  av1vk::Device d;
  trial(allowed);
  CHECK(d.Init(ci) && selected == 1 && events == "CABM");
  CHECK(d.dummy() && d.dummy()->id() == 1 && d.dummy()->host_ptr());
  alive(1);
  unsigned next_id = 2;
  auto probe = [&](MemType type, uint32_t mask, Fault fail, int want, const char *trace) {
    trial(mask, fail);
    av1vk::Buffer *b = d.CreateBuffer(257, type, "probe");
    if (want < 0) {
      CHECK(!b && d.buffer(next_id) == nullptr);
      if (fail == Fault::None && fixed) CHECK(d.error == "no compatible memory type: probe");
      if (fail == Fault::Bind) CHECK(d.error == "vkBindBufferMemory failed: probe");
      if (fail == Fault::Map) CHECK(d.error == "vkMapMemory failed: probe");
    } else {
      CHECK(b && b->id() == next_id && d.buffer(next_id) == b && b->size() == 512);
      ++next_id;
      CHECK(selected == static_cast<unsigned>(want));
      if (want == 0 || fail == Fault::Map) CHECK(!b->host_ptr());
      else {
        CHECK(b->host_ptr() == storage[2].data() && b->coherent() == bool(flags[want] & coherent));
        for (unsigned i=0; i < 512; ++i) CHECK(storage[2][i] == 0);
        CHECK(storage[2][512] == 0xee);
      }
      d.DestroyBuffer(b);
      CHECK(d.buffer(next_id-1) == nullptr);
    }
    CHECK(events == trace);
    alive(1);
  };
  for (MemType t : {MemType::HostRW, MemType::ReadBack, MemType::DeviceUpload, MemType::UploadUAV}) {
    probe(t, 5, Fault::None, fixed ? 2 : 0, fixed ? "CABMUDR" : "CABPDR");
    probe(t, 1, Fault::None, fixed ? -1 : 0, fixed ? "CD" : "CABPDR");
    probe(t, 0, Fault::None, -1, "CD");
    probe(t, allowed, Fault::Allocate, -1, "CAD");
    probe(t, allowed, Fault::Bind, fixed ? -1 : 1, fixed ? "CABDR" : "CABMUDR");
    probe(t, allowed, Fault::Map, fixed ? -1 : 1, fixed ? "CABMDR" : "CABMPDR");
    probe(t, allowed, Fault::None, 1, "CABMUDR");
  }
  for (MemType t : {MemType::ReadBack, MemType::HostRW})
    probe(t, 12, Fault::None, fixed ? 3 : 2, fixed ? "CABMFUDR" : "CABMUDR");
  for (MemType t : {MemType::DeviceUpload, MemType::UploadUAV})
    probe(t, 8, Fault::None, fixed ? -1 : 3, fixed ? "CD" : "CABMFUDR");
  for (MemType t : {MemType::DeviceOnly, MemType::DeviceOnlyConst})
    probe(t, 4, Fault::None, 2, "CABMUDR");

  unsigned value = 7;
  if (fixed) {
    trial(allowed);
    CHECK(!d.CreateBuffer(SIZE_MAX, MemType::DeviceOnly, "overflow"));
    CHECK(events.empty() && d.error == "buffer size overflow: overflow");
    auto *host_buffer = d.dummy();
    const size_t last = host_buffer->size() - sizeof(value);
    CHECK(!d.Upload(nullptr, &value, sizeof(value)));
    CHECK(!d.Upload(host_buffer, nullptr, sizeof(value)));
    CHECK(!d.Upload(host_buffer, &value, sizeof(value), last+1));
    CHECK(!d.Upload(host_buffer, &value, SIZE_MAX, 1));
    CHECK(d.Upload(host_buffer, nullptr, 0, host_buffer->size()));
    CHECK(d.Upload(host_buffer, &value, sizeof(value), last));
    CHECK(!std::memcmp(storage[1].data()+last, &value, sizeof(value)) && events.empty());

    trial(8);
    auto *cached_buffer = d.CreateBuffer(512, MemType::HostRW, "cached");
    CHECK(cached_buffer && !cached_buffer->coherent() && cached_buffer->id() == next_id);
    ++next_id;
    CHECK(events == "CABMF");
    for (const auto &[off, len, at, bytes] :
         std::array<std::array<VkDeviceSize,4>,6>{{
           {0,1,0,64}, {63,2,0,128}, {66,2,64,64}, {448,64,448,64},
           {511,1,448,64}, {65,0,64,VK_WHOLE_SIZE}}}) {
      trial(8);
      expected_start = at;
      expected_bytes = bytes;
      d.FlushHost(cached_buffer, off, len);
      d.InvalidateHost(cached_buffer, off, len);
      CHECK(events == "FF");
    }
    d.DestroyBuffer(cached_buffer);
    alive(1);
    transfers = true;
    auto reject = [&](Fault fail, const char *trace) {
      trial(1, fail);
      CHECK(!d.CreateBuffer(256, MemType::DeviceOnly, "unmapped"));
      CHECK(d.error == "device buffer clear failed: unmapped" && events == trace);
      CHECK(!d.buffer(next_id));
      ++next_id;
      alive(1);
    };
    reject(Fault::Pool,    "CABPDR");
    reject(Fault::Command, "CABPQpDR");
    reject(Fault::Begin,   "CABPQIpDR");
    reject(Fault::End,     "CABPQIZVEpDR");
    reject(Fault::Fence,   "CABPQIZVETpDR");
    reject(Fault::Submit,  "CABPQIZVETStpDR");

    trial(1);
    auto *destination = d.CreateBuffer(256, MemType::DeviceOnly, "unmapped");
    CHECK(destination && !destination->host_ptr() && destination->id() == next_id);
    CHECK(events == "CABPQIZVETSWtp");
    trial(allowed, Fault::Map);
    CHECK(!d.Upload(destination, &value, sizeof(value)));
    CHECK(events == "CABMDR" && !d.buffer(next_id+1));
    d.DestroyBuffer(destination);
    CHECK(!d.buffer(next_id));
  } else {
    // The historical implementation did not check ranges before staging.
    trial(allowed, Fault::Map);
    av1vk::Buffer destination;
    CHECK(!d.Upload(&destination, &value, sizeof(value)) && events == "CABMP");
    CHECK(d.buffer(next_id) && !d.buffer(next_id)->host_ptr());
    d.DestroyBuffer(d.buffer(next_id));
  }
  alive(1);
  d.Release();
  alive(0);
  if (fixed) {
    // Only run on the corrected branch. The old Init memsets a null mapping.
    for (auto fail : {Fault::None, Fault::Bind, Fault::Map}) {
      trial(fail == Fault::None ? 1 : allowed, fail);
      CHECK(!d.Init(ci) && d.dummy() == nullptr && d.buffer(1) == nullptr);
      CHECK(events == (fail == Fault::None ? "CD" : fail == Fault::Bind ? "CABDR" : "CABMDR"));
      d.Release();
      alive(0);
    }
  }
  std::printf("AVGUARD mode=%s cases=%u live=0 gpu=0\n", argv[1], cases);
}
