// SPDX-License-Identifier: MIT
// Driver-independent unit test. This does not perform Vulkan rendering.
#include "layer.cpp"
#include <cassert>
#include <fstream>
#include <string>

namespace {
std::string events;
bool fail = false;
template <class T> T token(uintptr_t value) { return (T)value; }
VkResult shader(VkDevice, const VkShaderModuleCreateInfo *, Alloc,
                VkShaderModule *out) {
  *out = token<VkShaderModule>(1);
  return VK_SUCCESS;
}
VkResult poolCreate(VkDevice, const VkCommandPoolCreateInfo *, Alloc,
                    VkCommandPool *out) {
  *out = token<VkCommandPool>(2);
  return VK_SUCCESS;
}
VkResult allocate(VkDevice, const VkCommandBufferAllocateInfo *,
                  VkCommandBuffer *out) {
  *out = token<VkCommandBuffer>(3);
  return VK_SUCCESS;
}
VkResult submit(VkQueue, U count, const VkSubmitInfo *, VkFence fence) {
  assert((count == 1 && !fence) || (!count && fence));
  events += count ? 'P' : 'F';
  return VK_SUCCESS;
}
VkResult wait(VkQueue) {
  events += 'W';
  return VK_SUCCESS;
}
void dropPool(VkDevice, VkCommandPool, Alloc) {}
void dropShader(VkDevice, VkShaderModule, Alloc) {}
Entry get(VkDevice, const char *name) {
#define MAP(api, fn)                                                           \
  if (!strcmp(name, "vk" #api))                                                \
  return Entry(static_cast<PFN_vk##api>(fn))
  MAP(CreateShaderModule, shader);
  MAP(CreateCommandPool, poolCreate);
  MAP(AllocateCommandBuffers, allocate);
  MAP(QueueSubmit, submit);
  MAP(QueueWaitIdle, wait);
  MAP(DestroyCommandPool, dropPool);
  MAP(DestroyShaderModule, dropShader);
  return nullptr;
}
VkResult testDispatch(const hsw::Dispatch *j, hsw::Report *r) {
  assert(j->lanes == 1024);
  if (!j->items) {
    events += 'C';
    r->limit = 1048613;
    return VK_SUCCESS;
  }
  assert(j->items == 1048613 && j->queue && j->cmd);
  events += 'D';
  U word = 0;
  assert(j->input.get(j->src, &word, sizeof(word)) && word == 0x5555);
  if (fail)
    return VK_ERROR_OUT_OF_DEVICE_MEMORY;
  ++word;
  assert(j->output.put(j->dst, &word, sizeof(word)));
  r->completed = j->items;
  r->submissions = 2;
  return VK_SUCCESS;
}
void check() {
  constexpr Size g = 1ull << 30, pos = 16 * g - 65536, dst = 4 * g - 65536;
  constexpr U n = 1048613;
  Device s{};
  auto q = token<VkQueue>(1);
  s.queues[q] = 1;
  s.get = get;
  s.run = testDispatch;
  auto pipe = token<VkPipeline>(2);
  auto set = token<VkDescriptorSet>(3);
  auto fence = token<VkFence>(4);
  auto &v = s.sets[set];
  v.top = token<VkAccelerationStructureKHR>(5);
  std::ifstream in("states.spv", std::ios::binary | std::ios::ate);
  assert(in && in.tellg() > 0);
  auto words = std::make_shared<std::vector<U>>(size_t(in.tellg()) / 4);
  in.seekg(0);
  in.read(reinterpret_cast<char *>(words->data()), words->size() * 4);
  assert(localSize(*words) == 128);
  auto corrupted = *words;
  corrupted[5] = 1;
  assert(!localSize(corrupted));
  s.pipelines[pipe] = words;
  void *mapped[2]{};
  for (U k = 0; k < 2; k++) {
    auto b = token<VkBuffer>(10 + k);
    auto m = token<VkDeviceMemory>(20 + k);
    auto off = k ? dst : pos;
    auto size = off + n * (k ? 4 : 16);
    s.buffers[b] = {size, size, m};
    auto &p = s.memory[m];
    p = std::make_shared<Memory>();
    assert(p->open(size));
    v.slots[k] = {b, off, VK_WHOLE_SIZE};
    assert(p->map(size, 4, &mapped[k]) == noMap);
    assert(p->map(off, 4, &mapped[k]) == VK_SUCCESS);
    assert(p->map(off, 4, &mapped[k]) == noMap);
    *static_cast<U *>(mapped[k]) = k ? 0xaaaa : 0x5555;
  }
  Command cmd{pipe, set, 8};
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  auto run = [&]() {
    events.clear();
    return terminal(s, q, si, fence, cmd);
  };
  si.waitSemaphoreCount = 1;
  assert(run() == invalid && events.empty());
  si.waitSemaphoreCount = 0;
  v.slots[1].range = 4;
  assert(run() == invalid && events.empty());
  v.slots[1].range = VK_WHOLE_SIZE;
  fail = true;
  assert(run() == deviceOOM && events == "CPWD" &&
         *static_cast<U *>(mapped[1]) == 0xaaaa);
  fail = false;
  assert(run() == VK_SUCCESS && events == "CPWDF" &&
         *static_cast<U *>(mapped[1]) == 0x5556);
  assert(!downstream);
  printf("PASS adapter unit abi=%zu order=%s\n", sizeof(void *) * 8,
         events.c_str());
}
} // namespace
int main() { check(); }
