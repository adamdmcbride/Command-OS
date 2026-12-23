// SPDX-License-Identifier: MIT
// Opt-in, terminal compute dispatch adapter for the Iris82 Mesa export.
// Vulkan loader negotiation adapted from ../iris72/trace.cpp.
#include "anv_hsw_dispatch.hpp"
#include "pool.hpp"
#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <limits>
#include <memory>
#include <mutex>
#include <sys/mman.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>
#include <vulkan/vk_layer.h>

namespace {
using Entry = PFN_vkVoidFunction;
struct Instance {
  VkInstance self;
  PFN_vkGetInstanceProcAddr get;
  PFN_GetPhysicalDeviceProcAddr physical;
  PFN_vkDestroyInstance destroy;
};

// Child handles share the dispatch table of their parent. Never hold the map
// lock across a call to a lower layer.
template <class Table> struct Registry {
  std::mutex mutex;
  std::unordered_map<void *, Table> data;
  static void *key(const void *object) {
    void *table;
    std::memcpy(&table, object, sizeof(table));
    return table;
  }
  void add(const void *object, Table entry) {
    std::lock_guard guard(mutex);
    data[key(object)] = entry;
  }
  Table get(const void *object, bool remove = false) {
    std::lock_guard guard(mutex);
    auto it = data.find(key(object));
    if (it == data.end())
      return {};
    auto entry = it->second;
    if (remove)
      data.erase(it);
    return entry;
  }
};
Registry<Instance> instances;

template <class Info> Info *link(const void *head, VkStructureType type) {
  for (auto *p = static_cast<const VkBaseInStructure *>(head); p;
       p = p->pNext) {
    if (p->sType != type)
      continue;
    auto *info = reinterpret_cast<Info *>(const_cast<VkBaseInStructure *>(p));
    if (info->function == VK_LAYER_LINK_INFO)
      return info;
  }
  return nullptr;
}

VKAPI_ATTR VkResult VKAPI_CALL
createInstance(const VkInstanceCreateInfo *info,
               const VkAllocationCallbacks *allocator, VkInstance *out) {
  auto *chain = link<VkLayerInstanceCreateInfo>(
      info->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO);
  if (!chain || !chain->u.pLayerInfo)
    return VK_ERROR_INITIALIZATION_FAILED;
  auto *layer = chain->u.pLayerInfo;
  auto get = layer->pfnNextGetInstanceProcAddr;
  auto physical = layer->pfnNextGetPhysicalDeviceProcAddr;
  auto next =
      reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance"));
  if (!next)
    return VK_ERROR_INITIALIZATION_FAILED;
  chain->u.pLayerInfo = layer->pNext;
  auto rc = next(info, allocator, out);
  if (rc == VK_SUCCESS) {
    auto destroy =
        reinterpret_cast<PFN_vkDestroyInstance>(get(*out, "vkDestroyInstance"));
    instances.add(*out, {*out, get, physical, destroy});
    std::fprintf(stderr, "iris83 instance abi=%zu\n", sizeof(void *) * 8);
  }
  return rc;
}
VKAPI_ATTR void VKAPI_CALL
destroyInstance(VkInstance i, const VkAllocationCallbacks *allocator) {
  if (i)
    instances.get(i, true).destroy(i, allocator);
}
using U = uint32_t;
using Size = VkDeviceSize;
using Alloc = const VkAllocationCallbacks *;
constexpr Size page = 65536;
constexpr auto invalid = VK_ERROR_FEATURE_NOT_PRESENT;
constexpr auto oom = VK_ERROR_OUT_OF_HOST_MEMORY;
constexpr auto deviceOOM = VK_ERROR_OUT_OF_DEVICE_MEMORY;
constexpr auto noMap = VK_ERROR_MEMORY_MAP_FAILED;
struct Memory {
  int fd = -1;
  Size size = 0;
  void *ptr = MAP_FAILED;
  size_t len = 0;
  ~Memory() {
    unmap();
    if (fd >= 0)
      close(fd);
  }
  void unmap() {
    if (ptr != MAP_FAILED)
      munmap(ptr, len);
    ptr = MAP_FAILED;
    len = 0;
  }
  bool open(Size n) {
    static_assert(sizeof(off_t) == 8);
    size = n;
    if (n >= (512ull << 20) && std::getenv("IRIS83_VOLUME")) {
      fd = pool::take(8);
      return fd >= 0;
    }
    fd = memfd_create("iris83", MFD_CLOEXEC);
    return fd >= 0 && !ftruncate(fd, off_t(n));
  }
  VkResult map(Size offset, Size n, void **out) {
    if (offset >= size || ptr != MAP_FAILED)
      return noMap;
    if (n == VK_WHOLE_SIZE)
      n = size - offset;
    Size delta = offset % page;
    if (!n || n > size - offset || n > SIZE_MAX - delta)
      return noMap;
    len = size_t(n + delta);
    ptr = mmap(nullptr, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
               off_t(offset - delta));
    if (ptr == MAP_FAILED)
      return noMap;
    *out = static_cast<char *>(ptr) + delta;
    return VK_SUCCESS;
  }
  int transfer(Size off, void *p, size_t n, bool write) {
    if (off >= size || n > size - off)
      return EINVAL;
    for (size_t done = 0; done < n;) {
      auto *at = static_cast<char *>(p) + done;
      ssize_t k = write ? pwrite(fd, at, n - done, off_t(off + done))
                        : pread(fd, at, n - done, off_t(off + done));
      if (k < 0 && errno == EINTR)
        continue;
      if (k <= 0)
        return EIO;
      done += size_t(k);
    }
    return 0;
  }
  hsw::Logical object() {
    return {this, size,
            [](void *s, uint64_t o, void *p, size_t n) {
              return static_cast<Memory *>(s)->transfer(o, p, n, false);
            },
            [](void *s, uint64_t o, const void *p, size_t n) {
              return static_cast<Memory *>(s)->transfer(
                  o, const_cast<void *>(p), n, true);
            }};
  }
};
struct Buffer {
  Size bytes, reserved;
  VkDeviceMemory memory{};
};
struct Set {
  VkAccelerationStructureKHR top{};
  VkDescriptorBufferInfo slots[2]{};
  bool bad = false;
};
struct Command {
  VkPipeline pipeline{};
  VkDescriptorSet set{};
  U groups = 0;
  bool bad = false;
};
using Code = std::shared_ptr<std::vector<U>>;
struct Device {
  VkDevice d;
  VkPhysicalDevice gpu;
  VkInstance instance;
  Instance parent;
  PFN_vkGetDeviceProcAddr get;
  hsw::Run run;
  void *lib;
  U mask;
  std::mutex mutex;
  std::unordered_map<VkBuffer, Buffer> buffers;
  std::unordered_map<VkDeviceMemory, std::shared_ptr<Memory>> memory;
  std::unordered_map<VkDescriptorSet, Set> sets;
  std::unordered_map<VkShaderModule, Code> shaders;
  std::unordered_map<VkPipeline, Code> pipelines;
  std::unordered_map<VkCommandBuffer, Command> commands;
  std::unordered_map<VkQueue, U> queues;
  ~Device() {
    if (lib)
      dlclose(lib);
  }
};
Registry<std::shared_ptr<Device>> devices;
#define LOCK(obj)                                                              \
  auto state = devices.get(obj);                                               \
  auto &s = *state;                                                            \
  std::lock_guard lock(s.mutex)
#define NEXT(name) reinterpret_cast<PFN_vk##name>(s.get(s.d, "vk" #name))
VKAPI_ATTR VkResult VKAPI_CALL createDevice(VkPhysicalDevice gpu,
                                            const VkDeviceCreateInfo *info,
                                            Alloc a, VkDevice *out) {
  auto *chain = link<VkLayerDeviceCreateInfo>(
      info->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO);
  if (!chain || !chain->u.pLayerInfo)
    return VK_ERROR_INITIALIZATION_FAILED;
  auto *layer = chain->u.pLayerInfo;
  auto get = layer->pfnNextGetDeviceProcAddr;
  auto next = reinterpret_cast<PFN_vkCreateDevice>(
      layer->pfnNextGetInstanceProcAddr(nullptr, "vkCreateDevice"));
  if (!next)
    return VK_ERROR_INITIALIZATION_FAILED;
  chain->u.pLayerInfo = layer->pNext;
  auto state = std::make_shared<Device>();
  auto &s = *state;
  s.parent = instances.get(gpu);
  s.instance = s.parent.self;
  s.get = get;
  s.gpu = gpu;
  if (!s.instance)
    return VK_ERROR_INITIALIZATION_FAILED;
  auto props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
      s.parent.get(s.instance, "vkGetPhysicalDeviceProperties"));
  VkPhysicalDeviceProperties p{};
  props(gpu, &p);
  auto ci = *info;
  std::vector<const char *> extensions;
  if (p.vendorID == 0x8086 && p.deviceID == 0x0a2e) {
    auto path = std::getenv("IRIS83_ICD");
    if (!path || *path != '/' ||
        !(s.lib = dlopen(path, RTLD_NOW | RTLD_NOLOAD)))
      return invalid;
    s.run = reinterpret_cast<hsw::Run>(dlsym(s.lib, "hasvkDispatch82"));
    if (!s.run)
      return invalid;
    VkPhysicalDeviceMemoryProperties m{};
    reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(s.parent.get(
        s.instance, "vkGetPhysicalDeviceMemoryProperties"))(gpu, &m);
    for (U i = 0; i < m.memoryTypeCount; ++i)
      if ((m.memoryTypes[i].propertyFlags & 6) == 6)
        s.mask |= 1u << i;
    bool host = false;
    for (U i = 0; i < ci.enabledExtensionCount; i++) {
      auto ext = ci.ppEnabledExtensionNames[i];
      extensions.push_back(ext);
      if (!strcmp(ext, VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME))
        host = true;
    }
    if (!host) {
      auto enumerate =
          reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(
              s.parent.get(s.instance, "vkEnumerateDeviceExtensionProperties"));
      U count = 0;
      if (!enumerate || enumerate(gpu, nullptr, &count, nullptr) != VK_SUCCESS)
        return invalid;
      std::vector<VkExtensionProperties> available(count);
      if (enumerate(gpu, nullptr, &count, available.data()) != VK_SUCCESS)
        return invalid;
      if (std::any_of(available.begin(), available.end(), [](auto &e) {
            return !strcmp(e.extensionName,
                           VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME);
          })) {
        extensions.push_back(VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME);
        ci.ppEnabledExtensionNames = extensions.data();
        ci.enabledExtensionCount++;
      }
    }
  }
  auto r = next(gpu, &ci, a, out);
  if (!r) {
    s.d = *out;
    devices.add(*out, state);
  }
  return r;
}
void DestroyDevice(VkDevice d, Alloc a) {
  if (!d)
    return;
  auto state = devices.get(d, true);
  auto &s = *state;
  NEXT(DestroyDevice)(d, a);
}
// Downstream tokens own no GPU-visible working data. Only dedicated,
// coherent, standalone storage descriptors may use the paging path.
VkResult CreateBuffer(VkDevice d, const VkBufferCreateInfo *i, Alloc a,
                      VkBuffer *out) {
  LOCK(d);
  auto next = NEXT(CreateBuffer);
  if (!s.run || i->size < (32ull << 20) ||
      i->usage != VK_BUFFER_USAGE_STORAGE_BUFFER_BIT || i->pNext || i->flags ||
      i->sharingMode != VK_SHARING_MODE_EXCLUSIVE)
    return next(d, i, a, out);
  if (i->size > (32ull << 30))
    return deviceOOM;
  auto ci = *i;
  ci.size = page;
  auto r = next(d, &ci, a, out);
  if (!r)
    s.buffers.emplace(*out,
                      Buffer{i->size, (i->size + page - 1) & ~(page - 1)});
  return r;
}
void DestroyBuffer(VkDevice d, VkBuffer b, Alloc a) {
  LOCK(d);
  s.buffers.erase(b);
  NEXT(DestroyBuffer)(d, b, a);
}
bool requirements(Device &s, VkBuffer b, VkMemoryRequirements *out) {
  auto it = s.buffers.find(b);
  if (it == s.buffers.end())
    return false;
  *out = {it->second.reserved, page, s.mask};
  return true;
}
void GetBufferMemoryRequirements(VkDevice d, VkBuffer b,
                                 VkMemoryRequirements *out) {
  LOCK(d);
  if (!requirements(s, b, out))
    NEXT(GetBufferMemoryRequirements)(d, b, out);
}
void GetBufferMemoryRequirements2(VkDevice d,
                                  const VkBufferMemoryRequirementsInfo2 *i,
                                  VkMemoryRequirements2 *out) {
  LOCK(d);
  NEXT(GetBufferMemoryRequirements2)(d, i, out);
  if (requirements(s, i->buffer, &out->memoryRequirements)) {
    for (auto *p = (VkBaseOutStructure *)out->pNext; p; p = p->pNext)
      if (p->sType == VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS) {
        auto *q = (VkMemoryDedicatedRequirements *)p;
        q->requiresDedicatedAllocation = q->prefersDedicatedAllocation =
            VK_TRUE;
      }
  }
}
VkResult AllocateMemory(VkDevice d, const VkMemoryAllocateInfo *i, Alloc a,
                        VkDeviceMemory *out) {
  LOCK(d);
  auto next = NEXT(AllocateMemory);
  VkBuffer dedicated{};
  bool other = false;
  for (auto *p = (const VkBaseInStructure *)i->pNext; p; p = p->pNext) {
    if (p->sType == VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO)
      dedicated = ((const VkMemoryDedicatedAllocateInfo *)p)->buffer;
    else if (p->sType != VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO ||
             ((const VkMemoryAllocateFlagsInfo *)p)->flags)
      other = true;
  }
  if (other || i->memoryTypeIndex >= 32 ||
      !(s.mask & (1u << i->memoryTypeIndex)))
    return next(d, i, a, out);
  for (auto &[key, b] : s.buffers)
    if (!b.memory && (!dedicated || dedicated == key) &&
        b.reserved == i->allocationSize) {
      auto m = std::make_shared<Memory>();
      if (!m->open(b.reserved))
        return oom;
      auto ci = *i;
      ci.allocationSize = page;
      auto r = next(d, &ci, a, out);
      if (!r) {
        s.memory.emplace(*out, m);
        fprintf(stderr, "iris83 allocation=%llu\n",
                (unsigned long long)m->size);
      }
      return r;
    }
  return next(d, i, a, out);
}
void FreeMemory(VkDevice d, VkDeviceMemory m, Alloc a) {
  LOCK(d);
  s.memory.erase(m);
  NEXT(FreeMemory)(d, m, a);
}
VkResult bind(Device &s, VkBuffer b, VkDeviceMemory m, Size o) {
  auto i = s.buffers.find(b);
  auto j = s.memory.find(m);
  if (i == s.buffers.end() && j == s.memory.end())
    return NEXT(BindBufferMemory)(s.d, b, m, o);
  if (i == s.buffers.end() || j == s.memory.end() || o ||
      i->second.reserved != j->second->size)
    return invalid;
  for (auto &e : s.buffers)
    if (e.second.memory == m)
      return invalid;
  auto r = NEXT(BindBufferMemory)(s.d, b, m, 0);
  if (!r)
    i->second.memory = m;
  return r;
}
VkResult BindBufferMemory(VkDevice d, VkBuffer b, VkDeviceMemory m, Size o) {
  LOCK(d);
  return bind(s, b, m, o);
}
VkResult BindBufferMemory2(VkDevice d, U n, const VkBindBufferMemoryInfo *p) {
  LOCK(d);
  for (U k = 0; k < n; k++)
    if (s.buffers.count(p[k].buffer) || s.memory.count(p[k].memory)) {
      if (n != 1 || p->pNext)
        return invalid;
      return bind(s, p->buffer, p->memory, p->memoryOffset);
    }
  return NEXT(BindBufferMemory2)(d, n, p);
}
VkResult MapMemory(VkDevice d, VkDeviceMemory m, Size o, Size n,
                   VkMemoryMapFlags f, void **out) {
  LOCK(d);
  auto it = s.memory.find(m);
  if (it == s.memory.end())
    return NEXT(MapMemory)(d, m, o, n, f, out);
  return f ? noMap : it->second->map(o, n, out);
}
void UnmapMemory(VkDevice d, VkDeviceMemory m) {
  LOCK(d);
  auto it = s.memory.find(m);
  if (it == s.memory.end())
    NEXT(UnmapMemory)(d, m);
  else
    it->second->unmap();
}
VkResult MapMemory2(VkDevice d, const VkMemoryMapInfo *i, void **out) {
  if (!i->pNext)
    return MapMemory(d, i->memory, i->offset, i->size, i->flags, out);
  LOCK(d);
  if (s.memory.count(i->memory))
    return invalid;
  return NEXT(MapMemory2)(d, i, out);
}
VkResult UnmapMemory2(VkDevice d, const VkMemoryUnmapInfo *i) {
  if (!i->pNext && !i->flags) {
    UnmapMemory(d, i->memory);
    return VK_SUCCESS;
  }
  LOCK(d);
  if (s.memory.count(i->memory))
    return invalid;
  return NEXT(UnmapMemory2)(d, i);
}
#define SYNC_OP(fn)                                                            \
  VkResult fn(VkDevice d, U n, const VkMappedMemoryRange *p) {                 \
    LOCK(d);                                                                   \
    for (U k = 0; k < n; k++)                                                  \
      if (!s.memory.count(p[k].memory)) {                                      \
        auto r = NEXT(fn)(d, 1, p + k);                                        \
        if (r)                                                                 \
          return r;                                                            \
      }                                                                        \
    return VK_SUCCESS;                                                         \
  }
SYNC_OP(FlushMappedMemoryRanges)
SYNC_OP(InvalidateMappedMemoryRanges)
void GetDeviceQueue(VkDevice d, U family, U index, VkQueue *out) {
  LOCK(d);
  NEXT(GetDeviceQueue)(d, family, index, out);
  if (*out)
    s.queues[*out] = family;
}
void GetDeviceQueue2(VkDevice d, const VkDeviceQueueInfo2 *i, VkQueue *out) {
  LOCK(d);
  NEXT(GetDeviceQueue2)(d, i, out);
  if (*out && !i->flags)
    s.queues[*out] = i->queueFamilyIndex;
}
VkResult CreateShaderModule(VkDevice d, const VkShaderModuleCreateInfo *i,
                            Alloc a, VkShaderModule *out) {
  LOCK(d);
  auto r = NEXT(CreateShaderModule)(d, i, a, out);
  if (!r && s.run && i->pCode && !i->flags && i->codeSize % 4 == 0)
    s.shaders[*out] =
        std::make_shared<std::vector<U>>(i->pCode, i->pCode + i->codeSize / 4);
  return r;
}
void DestroyShaderModule(VkDevice d, VkShaderModule m, Alloc a) {
  LOCK(d);
  s.shaders.erase(m);
  NEXT(DestroyShaderModule)(d, m, a);
}
VkResult CreateComputePipelines(VkDevice d, VkPipelineCache c, U n,
                                const VkComputePipelineCreateInfo *i, Alloc a,
                                VkPipeline *out) {
  LOCK(d);
  auto r = NEXT(CreateComputePipelines)(d, c, n, i, a, out);
  if (!r)
    for (U k = 0; k < n; k++) {
      auto &p = i[k];
      auto &f = p.stage;
      auto it = s.shaders.find(f.module);
      if (it != s.shaders.end() && !p.pNext && !p.flags && !f.pNext &&
          !f.flags && !f.pSpecializationInfo && !strcmp(f.pName, "main"))
        s.pipelines[out[k]] = it->second;
    }
  return r;
}
void DestroyPipeline(VkDevice d, VkPipeline p, Alloc a) {
  LOCK(d);
  s.pipelines.erase(p);
  NEXT(DestroyPipeline)(d, p, a);
}
VkResult AllocateDescriptorSets(VkDevice d,
                                const VkDescriptorSetAllocateInfo *i,
                                VkDescriptorSet *out) {
  LOCK(d);
  auto r = NEXT(AllocateDescriptorSets)(d, i, out);
  if (!r)
    for (U k = 0; k < i->descriptorSetCount; k++)
      s.sets.erase(out[k]);
  return r;
}
void UpdateDescriptorSets(VkDevice d, U n, const VkWriteDescriptorSet *w, U nc,
                          const VkCopyDescriptorSet *c) {
  LOCK(d);
  if (!s.run) {
    NEXT(UpdateDescriptorSets)(d, n, w, nc, c);
    return;
  }
  for (U k = 0; k < n; k++) {
    auto &v = w[k];
    auto &set = s.sets[v.dstSet];
    bool virtualSlot = false;
    if (v.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER &&
        v.pBufferInfo) {
      for (U j = 0; j < v.descriptorCount; j++)
        virtualSlot |= s.buffers.count(v.pBufferInfo[j].buffer) > 0;
      if (v.dstBinding >= 1 && v.dstBinding <= 2 && v.descriptorCount == 1 &&
          !v.dstArrayElement)
        set.slots[v.dstBinding - 1] = v.pBufferInfo[0];
      else if (virtualSlot)
        set.bad = true;
    } else if (v.descriptorType ==
                   VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR &&
               !v.dstBinding && v.descriptorCount == 1) {
      auto *as =
          static_cast<const VkWriteDescriptorSetAccelerationStructureKHR *>(
              v.pNext);
      if (as &&
          as->sType ==
              VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR &&
          as->accelerationStructureCount == 1)
        set.top = *as->pAccelerationStructures;
    } else
      set.bad = true;
    if (!virtualSlot)
      NEXT(UpdateDescriptorSets)(d, 1, &v, 0, nullptr);
  }
  for (U k = 0; k < nc; k++)
    s.sets[c[k].dstSet].bad = true;
  if (nc)
    NEXT(UpdateDescriptorSets)(d, 0, nullptr, nc, c);
}
bool paged(Device &s, Set &v) {
  return s.buffers.count(v.slots[0].buffer) ||
         s.buffers.count(v.slots[1].buffer);
}
VkResult BeginCommandBuffer(VkCommandBuffer b,
                            const VkCommandBufferBeginInfo *i) {
  LOCK(b);
  s.commands[b] = {};
  return NEXT(BeginCommandBuffer)(b, i);
}
void FreeCommandBuffers(VkDevice d, VkCommandPool pool, U n,
                        const VkCommandBuffer *bs) {
  LOCK(d);
  for (U j = 0; j < n; j++)
    s.commands.erase(bs[j]);
  NEXT(FreeCommandBuffers)(d, pool, n, bs);
}
void CmdBindPipeline(VkCommandBuffer b, VkPipelineBindPoint point,
                     VkPipeline p) {
  LOCK(b);
  auto &cmd = s.commands[b];
  if (cmd.groups)
    cmd.bad = true;
  if (point == VK_PIPELINE_BIND_POINT_COMPUTE)
    cmd.pipeline = p;
  NEXT(CmdBindPipeline)(b, point, p);
}
void CmdBindDescriptorSets(VkCommandBuffer b, VkPipelineBindPoint point,
                           VkPipelineLayout l, U start, U n,
                           const VkDescriptorSet *sets, U offsets, const U *o) {
  LOCK(b);
  auto &cmd = s.commands[b];
  if (cmd.groups)
    cmd.bad = true;
  if (point == VK_PIPELINE_BIND_POINT_COMPUTE && !start && n)
    cmd.set = *sets;
  for (U k = 0; k < n; k++)
    if (paged(s, s.sets[sets[k]])) {
      if (start || n != 1 || offsets || point != VK_PIPELINE_BIND_POINT_COMPUTE)
        cmd.bad = true;
      return;
    }
  NEXT(CmdBindDescriptorSets)(b, point, l, start, n, sets, offsets, o);
}
void CmdDispatch(VkCommandBuffer b, U x, U y, U z) {
  LOCK(b);
  auto &cmd = s.commands[b];
  if (cmd.groups)
    cmd.bad = true;
  if (!paged(s, s.sets[cmd.set])) {
    NEXT(CmdDispatch)(b, x, y, z);
    return;
  }
  if (y != 1 || z != 1 || !x)
    cmd.bad = true;
  cmd.groups = x;
}
// Downstream dispatch avoids reentering the adapter for imports and fences.
static thread_local Device *downstream;
Entry direct(VkInstance i, const char *name) {
  if (!strcmp(name, "vkGetDeviceProcAddr"))
    return Entry(downstream->get);
  return downstream->parent.get(i, name);
}
// One compute entry point. Resolve either the literal or constant-ID
// workgroup size. The compiler independently proves the loop stride.
U localSize(const std::vector<U> &spv) {
  if (spv.size() < 5 || spv[0] != 0x07230203)
    return 0;
  U xyz[3] = {}, entries = 0, sizes = 0;
  bool ids = false;
  std::unordered_map<U, U> constants;
  for (size_t p = 5; p < spv.size();) {
    auto op = spv[p] & 65535, words = spv[p] >> 16;
    if (!words || words > spv.size() - p)
      return 0;
    auto *v = spv.data() + p;
    if (op == 15)
      ++entries;
    if (op == 43 && words == 4)
      constants[v[2]] = v[3];
    if (words == 6 && ((op == 16 && v[2] == 17) || (op == 331 && v[2] == 38))) {
      ids = op == 331;
      ++sizes;
      std::copy(v + 3, v + 6, xyz);
    }
    p += words;
  }
  if (ids)
    for (auto &v : xyz)
      v = constants[v];
  return entries == 1 && sizes == 1 && xyz[1] == 1 && xyz[2] == 1 ? xyz[0] : 0;
}
struct Resources {
  Device &s;
  VkCommandPool pool{};
  VkShaderModule shader{};
  ~Resources() {
    if (pool)
      NEXT(DestroyCommandPool)(s.d, pool, nullptr);
    if (shader)
      NEXT(DestroyShaderModule)(s.d, shader, nullptr);
    downstream = nullptr;
  }
};
#define TRY(call)                                                              \
  do {                                                                         \
    VkResult r_ = (call);                                                      \
    if (r_ != VK_SUCCESS)                                                      \
      return r_;                                                               \
  } while (0)
VkResult terminal(Device &s, VkQueue q, const VkSubmitInfo &i, VkFence f,
                  Command cmd) {
  if (i.pNext || i.commandBufferCount != 1 || i.signalSemaphoreCount ||
      i.waitSemaphoreCount || !s.queues.count(q) ||
      !s.pipelines.count(cmd.pipeline) || !s.run)
    return invalid;
  auto &set = s.sets.at(cmd.set);
  if (!set.top || set.bad)
    return invalid;
  auto code = s.pipelines.at(cmd.pipeline);
  U local = localSize(*code);
  if (!local || cmd.groups > UINT32_MAX / local)
    return invalid;
  Size n = 0;
  Memory *memory[2]{};
  for (U k = 0; k < 2; k++) {
    auto &slot = set.slots[k];
    auto b = s.buffers.find(slot.buffer);
    if (b == s.buffers.end() || slot.offset >= b->second.bytes)
      return invalid;
    auto m = s.memory.find(b->second.memory);
    if (m == s.memory.end())
      return invalid;
    memory[k] = m->second.get();
    Size avail = b->second.bytes - slot.offset,
         range = slot.range == VK_WHOLE_SIZE ? avail : slot.range;
    U stride = k ? 4 : 16;
    if (!range || range > avail || range % stride || slot.offset % stride)
      return invalid;
    if (k && n != range / stride)
      return invalid;
    n = range / stride;
  }
  if (memory[0] == memory[1])
    return invalid;
  Resources resources{s};
  VkShaderModuleCreateInfo shader{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                  nullptr, 0, code->size() * 4, code->data()};
  TRY(NEXT(CreateShaderModule)(s.d, &shader, nullptr, &resources.shader));
  downstream = &s;
  hsw::Dispatch job{direct,
                    s.instance,
                    s.gpu,
                    s.d,
                    {},
                    {},
                    {},
                    resources.shader,
                    memory[0]->object(),
                    memory[1]->object(),
                    set.slots[0].offset,
                    set.slots[1].offset,
                    0,
                    20u << 20,
                    cmd.groups * local};
  hsw::Report report{};
  TRY(s.run(&job, &report));
  if (report.limit != n)
    return invalid;
  VkCommandPoolCreateInfo pool{
      VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
      VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, s.queues.at(q)};
  TRY(NEXT(CreateCommandPool)(s.d, &pool, nullptr, &resources.pool));
  VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                 nullptr, resources.pool,
                                 VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
  TRY(NEXT(AllocateCommandBuffers)(s.d, &ai, &job.cmd));
  job.items = n;
  job.queue = q;
  job.top = set.top;
  // Execute producer commands first. The independent queue fence belongs
  // to the application and must not signal until the host writeback ends.
  TRY(NEXT(QueueSubmit)(q, 1, &i, VK_NULL_HANDLE));
  TRY(NEXT(QueueWaitIdle)(q));
  auto result = s.run(&job, &report);
  if (result) {
    if (result == VK_TIMEOUT)
      NEXT(QueueWaitIdle)(q);
    return result;
  }
  if (report.completed != n || !report.submissions)
    return VK_ERROR_UNKNOWN;
  fprintf(stderr, "iris83 completed=%llu submissions=%u peak=%zu lanes=%u\n",
          (unsigned long long)report.completed, report.submissions, report.peak,
          job.lanes);
  return f ? NEXT(QueueSubmit)(q, 0, nullptr, f) : VK_SUCCESS;
}
VkResult QueueSubmit(VkQueue q, U n, const VkSubmitInfo *i, VkFence f) {
  LOCK(q);
  for (U j = 0; j < n; j++)
    for (U k = 0; k < i[j].commandBufferCount; k++) {
      auto &cmd = s.commands[i[j].pCommandBuffers[k]];
      if (cmd.bad)
        return invalid;
      if (cmd.groups)
        return n == 1 ? terminal(s, q, i[j], f, cmd) : invalid;
    }
  return NEXT(QueueSubmit)(q, n, i, f);
}
VkResult QueueSubmit2(VkQueue q, U n, const VkSubmitInfo2 *i, VkFence f) {
  LOCK(q);
  for (U j = 0; j < n; j++)
    for (U k = 0; k < i[j].commandBufferInfoCount; k++) {
      auto &cmd = s.commands[i[j].pCommandBufferInfos[k].commandBuffer];
      if (cmd.bad || cmd.groups)
        return invalid;
    }
  return NEXT(QueueSubmit2)(q, n, i, f);
}
VKAPI_ATTR Entry VKAPI_CALL getDevice(VkDevice d, const char *name);
Entry knownDevice(const char *name) {
  if (!strcmp(name, "vkGetDeviceProcAddr"))
    return Entry(getDevice);
#define FN(n)                                                                  \
  if (!strcmp(name, "vk" #n))                                                  \
    return Entry(n);
#define ALIAS(n) FN(n) if (!strcmp(name, "vk" #n "KHR")) return Entry(n);
  // clang-format off
  FN(DestroyDevice) FN(GetDeviceQueue) FN(GetDeviceQueue2)
  FN(CreateBuffer) FN(DestroyBuffer) FN(GetBufferMemoryRequirements)
  ALIAS(GetBufferMemoryRequirements2) FN(AllocateMemory) FN(FreeMemory)
  FN(BindBufferMemory) ALIAS(BindBufferMemory2) FN(MapMemory) FN(UnmapMemory)
  ALIAS(MapMemory2) ALIAS(UnmapMemory2) FN(FlushMappedMemoryRanges)
  FN(InvalidateMappedMemoryRanges) FN(CreateShaderModule) FN(DestroyShaderModule)
  FN(CreateComputePipelines) FN(DestroyPipeline) FN(AllocateDescriptorSets)
  FN(UpdateDescriptorSets) FN(BeginCommandBuffer) FN(FreeCommandBuffers)
  FN(CmdBindPipeline) FN(CmdBindDescriptorSets) FN(CmdDispatch) FN(QueueSubmit)
  ALIAS(QueueSubmit2)
      // clang-format on
      return nullptr;
}
VKAPI_ATTR Entry VKAPI_CALL getDevice(VkDevice d, const char *name) {
  if (auto f = knownDevice(name))
    return f;
  if (d)
    if (auto next = devices.get(d)->get)
      return next(d, name);
  return nullptr;
}
VKAPI_ATTR Entry VKAPI_CALL getInstance(VkInstance i, const char *name) {
  if (!std::strcmp(name, "vkGetInstanceProcAddr"))
    return Entry(getInstance);
  if (!std::strcmp(name, "vkCreateInstance"))
    return Entry(createInstance);
  if (!i)
    return nullptr;
  if (!std::strcmp(name, "vkDestroyInstance"))
    return Entry(destroyInstance);
  if (!std::strcmp(name, "vkCreateDevice"))
    return Entry(createDevice);
  if (auto f = knownDevice(name))
    return f;
  if (auto next = instances.get(i).get)
    return next(i, name);
  return nullptr;
}
VKAPI_ATTR Entry VKAPI_CALL getPhysical(VkInstance i, const char *name) {
  if (i)
    if (auto next = instances.get(i).physical)
      return next(i, name);
  return nullptr;
}
} // namespace

extern "C" __attribute__((visibility("default"))) VKAPI_ATTR VkResult VKAPI_CALL
vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *iface) {
  if (!iface || iface->loaderLayerInterfaceVersion < 2)
    return VK_ERROR_INITIALIZATION_FAILED;
  iface->loaderLayerInterfaceVersion = 2;
  iface->pfnGetInstanceProcAddr = getInstance;
  iface->pfnGetDeviceProcAddr = getDevice;
  iface->pfnGetPhysicalDeviceProcAddr = getPhysical;
  return VK_SUCCESS;
}
