// SPDX-License-Identifier: Apache-2.0 AND MIT
// Independent paged workload. The Vulkan host is adapted from the MIT
// Command Iris69 tile probe. No CTS files or test executable are patched.
// Centroid decoding adapted from vktRayQueryOpacityMicromapTests.cpp,
// Copyright (c) 2022 The Khronos Group Inc. and NVIDIA Corporation.
// Map generator adapted from deRandom.c, Copyright 2014 The Android Open
// Source Project. Both under Apache 2.0, see ../iris70/LICENSE-2.0.txt.
// Changes: fixed depth, raw float storage, bounded passes and a miss control.
#include "anv_hsw_residency.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>
using std::string;
static void require(bool condition, const string &error) {
  if (!condition)
    throw std::runtime_error(error);
}
#define VK(call)                                                               \
  do {                                                                         \
    VkResult status = (call);                                                  \
    require(status == VK_SUCCESS,                                              \
            #call " returned " + std::to_string(status));                      \
  } while (false)
using U = uint32_t;
static VkDeviceSize aligned(VkDeviceSize size, VkDeviceSize alignment) {
  return (size + alignment - 1) & ~(alignment - 1);
}
struct Buffer {
  VkBuffer buffer;
  VkDeviceAddress address;
  VkDeviceMemory memory;
  VkDeviceSize size;
};
struct Lab {
  VkInstance instance{};
  VkPhysicalDevice gpu{};
  VkDevice device{};
  VkQueue queue{};
  VkCommandPool pool{};
  VkCommandBuffer cb{};
  VkQueryPool timer{};
  VkPhysicalDeviceMemoryProperties mem{};
  VkPhysicalDeviceAccelerationStructurePropertiesKHR asProps{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
  U bits{};
  float period{};
  std::vector<Buffer> buffers;
  std::vector<VkAccelerationStructureKHR> structures;
#define FNS(X)                                                                 \
  X(GetAccelerationStructureBuildSizesKHR)                                     \
  X(CreateAccelerationStructureKHR) X(CmdBuildAccelerationStructuresKHR)       \
      X(GetAccelerationStructureDeviceAddressKHR)                              \
          X(DestroyAccelerationStructureKHR) X(GetMicromapBuildSizesEXT)       \
              X(CreateMicromapEXT) X(CmdBuildMicromapsEXT)                     \
                  X(DestroyMicromapEXT)
#define PTR(fn) PFN_vk##fn fn{};
  FNS(PTR)
  Lab() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Command Iris paged ray queries";
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    VK(vkCreateInstance(&ci, nullptr, &instance));
    U n = 0;
    VK(vkEnumeratePhysicalDevices(instance, &n, nullptr));
    std::vector<VkPhysicalDevice> gpus(n);
    VK(vkEnumeratePhysicalDevices(instance, &n, gpus.data()));
    for (auto candidate : gpus) {
      VkPhysicalDeviceProperties p{};
      vkGetPhysicalDeviceProperties(candidate, &p);
      if (p.vendorID == 0x8086 && p.deviceID == 0x0a2e)
        gpu = candidate;
    }
    require(gpu != VK_NULL_HANDLE, "Selected physical GPU unavailable");
    VkPhysicalDeviceOpacityMicromapPropertiesEXT limits{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_PROPERTIES_EXT};
    asProps.pNext = &limits;
    VkPhysicalDeviceProperties2 p{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &asProps};
    vkGetPhysicalDeviceProperties2(gpu, &p);
    period = p.properties.limits.timestampPeriod;
    vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, families.data());
    U family = 0;
    while (family < n &&
           (!(families[family].queueFlags & VK_QUEUE_COMPUTE_BIT) ||
            !families[family].timestampValidBits))
      ++family;
    require(family < n, "No compute timer");
    bits = families[family].timestampValidBits;
    std::cout << "device=" << p.properties.deviceName << " family=" << family
              << " timer_ns=" << period << " maxStorageBufferRange="
              << p.properties.limits.maxStorageBufferRange
              << " max4=" << limits.maxOpacity4StateSubdivisionLevel
              << std::endl;
    maxLevel = limits.maxOpacity4StateSubdivisionLevel;
    VkPhysicalDeviceOpacityMicromapFeaturesEXT mm{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT};
    VkPhysicalDeviceRayQueryFeaturesKHR rq{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR as{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
    VkPhysicalDeviceVulkan12Features core{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &as};
    as.pNext = &rq;
    rq.pNext = &mm;
    as.accelerationStructure = mm.micromap = rq.rayQuery = VK_TRUE;
    core.bufferDeviceAddress = core.scalarBlockLayout = VK_TRUE;
    const char *ext[] = {VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
                         VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
                         VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME,
                         VK_KHR_RAY_QUERY_EXTENSION_NAME,
                         VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME};
    float priority = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                               nullptr,
                               0,
                               family,
                               1,
                               &priority};
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &core};
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = 5;
    di.ppEnabledExtensionNames = ext;
    VK(vkCreateDevice(gpu, &di, nullptr, &device));
    vkGetDeviceQueue(device, family, 0, &queue);
#define LOAD(fn)                                                               \
  fn = (PFN_vk##fn)vkGetDeviceProcAddr(device, "vk" #fn);                      \
  require(fn != nullptr, #fn);
    FNS(LOAD)
    VkCommandPoolCreateInfo pci{
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
        VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family};
    VK(vkCreateCommandPool(device, &pci, nullptr, &pool));
    VkCommandBufferAllocateInfo ai{
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
        VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VK(vkAllocateCommandBuffers(device, &ai, &cb));
    VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr,
                            0, VK_QUERY_TYPE_TIMESTAMP, 2};
    VK(vkCreateQueryPool(device, &q, nullptr, &timer));
  }
  VkDeviceMemory memory(VkMemoryRequirements req, bool host, bool address) {
    U flags = host ? (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
                   : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkMemoryAllocateFlagsInfo f{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,
                                nullptr, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                           address ? &f : nullptr, req.size};
    for (; a.memoryTypeIndex < mem.memoryTypeCount; ++a.memoryTypeIndex)
      if ((req.memoryTypeBits & (1u << a.memoryTypeIndex)) &&
          (mem.memoryTypes[a.memoryTypeIndex].propertyFlags & flags) == flags)
        break;
    require(a.memoryTypeIndex < mem.memoryTypeCount, "No memory type");
    VkDeviceMemory result{};
    VK(vkAllocateMemory(device, &a, nullptr, &result));
    return result;
  }
  Buffer buffer(VkDeviceSize size, U usage, bool host = false,
                const void *data = nullptr) {
    Buffer b{};
    b.size = size;
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0,
                            size,
                            usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT};
    VK(vkCreateBuffer(device, &info, nullptr, &b.buffer));
    VkMemoryRequirements r{};
    vkGetBufferMemoryRequirements(device, b.buffer, &r);
    b.memory = memory(r, host, true);
    VK(vkBindBufferMemory(device, b.buffer, b.memory, 0));
    VkBufferDeviceAddressInfo a{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,
                                nullptr, b.buffer};
    b.address = vkGetBufferDeviceAddress(device, &a);
    require(b.address != 0, "Missing address");
    if (data) {
      void *mapped = nullptr;
      VK(vkMapMemory(device, b.memory, 0, size, 0, &mapped));
      std::memcpy(mapped, data, size);
      vkUnmapMemory(device, b.memory);
    }
    buffers.push_back(b);
    return b;
  }
  void begin() {
    VK(vkResetCommandBuffer(cb, 0));
    VkCommandBufferBeginInfo start{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                   nullptr,
                                   VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK(vkBeginCommandBuffer(cb, &start));
    vkCmdResetQueryPool(cb, timer, 0, 2);
  }
  void barrier() {
    VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                      VK_ACCESS_MEMORY_WRITE_BIT,
                      VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &m, 0,
                         nullptr, 0, nullptr);
  }
  void start() {
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timer, 0);
  }
  double end() {
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timer, 1);
    VK(vkEndCommandBuffer(cb));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    VK(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));
    uint64_t ticks[2]{};
    VK(vkGetQueryPoolResults(device, timer, 0, 2, sizeof(ticks), ticks, 8,
                             VK_QUERY_RESULT_64_BIT |
                                 VK_QUERY_RESULT_WAIT_BIT));
    double ms = double((ticks[1] - ticks[0]) & (~uint64_t(0) >> (64 - bits))) *
                period * 1e-6;
    require(ms > 0 && std::isfinite(ms), "Invalid timer");
    return ms;
  }
  VkAccelerationStructureKHR build(VkAccelerationStructureGeometryKHR g,
                                   U count) {
    bool top = g.geometryType == VK_GEOMETRY_TYPE_INSTANCES_KHR;
    VkAccelerationStructureBuildGeometryInfoKHR i{
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    i.type = top ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR
                 : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    i.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    if (!top)
      i.flags |=
          VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_DISABLE_OPACITY_MICROMAPS_BIT_EXT;
    i.geometryCount = 1;
    i.pGeometries = &g;
    VkAccelerationStructureBuildSizesInfoKHR sizes{
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    GetAccelerationStructureBuildSizesKHR(
        device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &i, &count,
        &sizes);
    VkAccelerationStructureCreateInfoKHR create{
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
    create.type = i.type;
    create.size = sizes.accelerationStructureSize;

    const auto storage = buffer(
        create.size, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR);
    create.buffer = storage.buffer;
    VK(CreateAccelerationStructureKHR(device, &create, nullptr,
                                      &i.dstAccelerationStructure));
    structures.push_back(i.dstAccelerationStructure);
    U align = asProps.minAccelerationStructureScratchOffsetAlignment;
    auto scratch = buffer(sizes.buildScratchSize + align,
                          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    i.scratchData.deviceAddress = aligned(scratch.address, align);
    VkAccelerationStructureBuildRangeInfoKHR range{count};
    const auto *ranges = &range;
    begin();
    barrier();
    start();
    CmdBuildAccelerationStructuresKHR(cb, 1, &i, &ranges);
    double ms = end();
    std::cout << (top ? "TLAS" : "BLAS") << " primitives=" << count
              << " bytes=" << create.size << " build_ms=" << ms << std::endl;
    return i.dstAccelerationStructure;
  }
  VkShaderModule shader(const string &name) {
    std::ifstream file(name, std::ios::binary | std::ios::ate);
    require(file.good(), "Missing " + name);
    size_t bytes = file.tellg();
    require(bytes > 20 && bytes % 4 == 0 && bytes < 1 << 22, "Bad SPIR-V size");
    std::vector<U> data(bytes / 4);
    file.seekg(0);
    file.read(reinterpret_cast<char *>(data.data()), bytes);
    require(file.good(), "Short shader");
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                nullptr, 0, bytes, data.data()};
    VkShaderModule m;
    VK(vkCreateShaderModule(device, &ci, nullptr, &m));
    return m;
  }
  U maxLevel{};
  void run(bool full);
  ~Lab() {
    for (auto it = structures.rbegin(); it != structures.rend(); ++it)
      DestroyAccelerationStructureKHR(device, *it, nullptr);
    for (auto &b : buffers) {
      vkDestroyBuffer(device, b.buffer, nullptr);
      vkFreeMemory(device, b.memory, nullptr);
    }
    vkDestroyQueryPool(device, timer, nullptr);
    vkDestroyCommandPool(device, pool, nullptr);
    vkDestroyDevice(device, nullptr);
    vkDestroyInstance(instance, nullptr);
  }
};

// Deinterleave the 30-bit microtriangle index and recover orientation.
struct Origin { float x, y, z, w; };
static_assert(sizeof(Origin) == 16);
static Origin origin(U index) {
  U d = index;
  d = ((d >> 1) & 0x22222222u) | ((d << 1) & 0x44444444u) | (d & 0x99999999u);
  d = ((d >> 2) & 0x0c0c0c0cu) | ((d << 2) & 0x30303030u) | (d & 0xc3c3c3c3u);
  d = ((d >> 4) & 0x00f000f0u) | ((d << 4) & 0x0f000f00u) | (d & 0xf00ff00fu);
  d = ((d >> 8) & 0x0000ff00u) | ((d << 8) & 0x00ff0000u) | (d & 0xff0000ffu);
  U f = (d & 0xffffu) | ((d << 16) & ~d);
  f ^= (f >> 1) & 0x7fff7fffu;
  f ^= (f >> 2) & 0x3fff3fffu;
  f ^= (f >> 4) & 0x0fff0fffu;
  f ^= (f >> 8) & 0x00ff00ffu;
  const U t = (f ^ d) >> 16;
  const U x = ((f & ~t) | (d & ~t) | (~d & ~f & t)) & 32767;
  const U y = ((f >> 16) ^ d) & 32767;
  const U z = (~f & ~t) | (d & ~t) | (~d & f & t);
  const bool up = (x ^ y ^ z) & 1;
  const float scale = 1.f / 32768;
  const float delta = (up ? 1.f : -1.f) / 3 * scale;
  return {(x + !up) * scale + delta, (y + !up) * scale + delta, 1, 0};
}

static void mapBytes(uint8_t *dst, U bytes) {
  constexpr U seed = 1614676838u;
  U a = (0u - seed) ^ 123456789u, b = 362436069u * seed;
  U c = 521288629u ^ (seed >> 7), d = 88675123u ^ (seed << 3);
  for (U i=0; i<bytes; ++i) {
    const U t = a ^ (a << 11);
    a=b;
    b=c;
    c=d;
    d ^= (d >> 19) ^ t ^ (t >> 8);
    dst[i] = uint8_t(d);
  }
}

void Lab::run(bool full) {
  // Match the original level 12 pipeline's loop bound. A level 13 pass
  // plus the level 15 BLAS alone would exceed the 1536 MiB Vulkan heap.
  constexpr U level = 15, total = 1u << 30, count = 1u << 24;
  constexpr U parts = total / count;
  constexpr size_t inBytes = count * sizeof(Origin), outBytes = count * sizeof(U);
  require(maxLevel >= level, "unsupported depth");
  VkMicromapUsageEXT usage{1, level, VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT};
  VkMicromapBuildInfoEXT info{VK_STRUCTURE_TYPE_MICROMAP_BUILD_INFO_EXT};
  info.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;
  info.mode = VK_BUILD_MICROMAP_MODE_BUILD_EXT;
  info.pUsageCounts = &usage;
  info.usageCountsCount = 1;
  VkMicromapBuildSizesInfoEXT sizes{
      VK_STRUCTURE_TYPE_MICROMAP_BUILD_SIZES_INFO_EXT};
  GetMicromapBuildSizesEXT(
      device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &sizes);
  require(sizes.micromapSize >= total / 4 &&
              sizes.micromapSize <= total / 4 + 4096,
          "unexpected four-state allocation");
  auto storage =
      buffer(sizes.micromapSize, VK_BUFFER_USAGE_MICROMAP_STORAGE_BIT_EXT);
  VkMicromapCreateInfoEXT create{VK_STRUCTURE_TYPE_MICROMAP_CREATE_INFO_EXT};
  create.type = info.type;
  create.buffer = storage.buffer;
  create.size = storage.size;
  VK(CreateMicromapEXT(device, &create, nullptr, &info.dstMicromap));
  auto scratch =
      buffer(sizes.buildScratchSize + 256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
  info.scratchData.deviceAddress = aligned(scratch.address, 256);
  auto input =
      buffer(total / 4 + 512,
             VK_BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT_EXT, true);
  void *mapped = nullptr;
  VK(vkMapMemory(device, input.memory, 0, input.size, 0, &mapped));
  VkMicromapTriangleEXT tri{0, uint16_t(level),
                            VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT};
  auto delta = aligned(input.address, 256) - input.address;
  auto *startOfData = static_cast<uint8_t *>(mapped) + delta;
  std::memcpy(startOfData, &tri, sizeof(tri));
  mapBytes(startOfData + 256, total / 4);
  vkUnmapMemory(device, input.memory);
  info.triangleArray.deviceAddress = input.address + delta;
  info.triangleArrayStride = sizeof(tri);
  info.data.deviceAddress = input.address + delta + 256;
  begin();
  start();
  CmdBuildMicromapsEXT(cb, 1, &info);
  barrier();
  double buildMs = end();
  std::cout << "level=" << level << " map_bytes=" << storage.size
            << " build_ms=" << buildMs << std::endl;
  vkDestroyBuffer(device, input.buffer, nullptr);
  vkFreeMemory(device, input.memory, nullptr);
  buffers.pop_back();

  VkAccelerationStructureTrianglesOpacityMicromapEXT attach{
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_TRIANGLES_OPACITY_MICROMAP_EXT};
  attach.indexType = VK_INDEX_TYPE_NONE_KHR;
  attach.micromap = info.dstMicromap;
  attach.usageCountsCount = 1;
  attach.pUsageCounts = &usage;
  float vertices[]{0, 0, 0, 1, 0, 0, 0, 1, 0};
  constexpr U buildInput =
      VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
  VkAccelerationStructureGeometryKHR geo{
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
  geo.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
  auto &t = geo.geometry.triangles;
  t.sType =
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
  t.pNext = &attach;
  t.vertexData.deviceAddress =
      buffer(sizeof(vertices), buildInput, true, vertices).address;
  t.vertexStride = 12;
  t.maxVertex = 2;
  t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
  t.indexType = VK_INDEX_TYPE_NONE_KHR;
  auto blas = build(geo, 1);
  DestroyMicromapEXT(device, info.dstMicromap, nullptr);
  VkAccelerationStructureDeviceAddressInfoKHR address{
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, nullptr,
      blas};
  VkAccelerationStructureInstanceKHR inst{};
  for (U axis=0; axis<3; ++axis)
    inst.transform.matrix[axis][axis] = 1;
  inst.mask = 255;
  inst.flags = VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR |
               VK_GEOMETRY_INSTANCE_DISABLE_OPACITY_MICROMAPS_BIT_EXT;
  inst.accelerationStructureReference =
      GetAccelerationStructureDeviceAddressKHR(device, &address);
  VkAccelerationStructureGeometryKHR ig{
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
  ig.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
  ig.geometry.instances.sType =
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
  ig.geometry.instances.data.deviceAddress =
      buffer(sizeof(inst), buildInput, true, &inst).address;
  auto top = build(ig, 1);
  VkDescriptorSetLayoutBinding bindings[] = {
      {0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1,
       VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
      {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT,
       nullptr},
      {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT,
       nullptr}};
  VkDescriptorSetLayoutCreateInfo dsci{
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3,
      bindings};
  VkDescriptorSetLayout setLayout;
  VK(vkCreateDescriptorSetLayout(device, &dsci, nullptr, &setLayout));
  VkDescriptorPoolSize counts[] = {{bindings[0].descriptorType, 1},
                                   {bindings[1].descriptorType, 2}};
  VkDescriptorPoolCreateInfo dpci{
      VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 2, counts};
  VkDescriptorPool descriptors;
  VK(vkCreateDescriptorPool(device, &dpci, nullptr, &descriptors));
  VkDescriptorSetAllocateInfo alloc{
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, descriptors, 1,
      &setLayout};
  VkDescriptorSet set;
  VK(vkAllocateDescriptorSets(device, &alloc, &set));
  VkWriteDescriptorSetAccelerationStructureKHR acc{
      VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR,
      nullptr, 1, &top};
  VkPipelineLayoutCreateInfo lci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                 nullptr, 0, 1, &setLayout};
  VkPipelineLayout layout;
  VK(vkCreatePipelineLayout(device, &lci, nullptr, &layout));
  VkComputePipelineCreateInfo ci{
      VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
              nullptr,
              0,
              VK_SHADER_STAGE_COMPUTE_BIT,
              shader("12.spv"),
              "main"};
  ci.layout = layout;
  VkPipeline pipe;
  VK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &pipe));
  hsw::ResidentSet<2> pages(gpu, device, inBytes + outBytes);
  require(!pages.open(0, uint64_t(total) * 16, inBytes) &&
          !pages.open(1, uint64_t(total) * 4, outBytes), "open stores");
  auto pass = [&](U part, bool control) {
    const uint64_t a = uint64_t(part) * inBytes;
    const uint64_t b = uint64_t(part) * outBytes;
    VK(pages.pin(0, a, inBytes));
    VK(pages.pin(1, b, outBytes));
    require(pages.used() == inBytes + outBytes, "unaccounted residency");
    auto *src = static_cast<Origin *>(pages.host(0));
    for (U k = 0; k < count; ++k) {
      src[k] = origin(part * count + k);
      if (control && (k & 1)) src[k].x += 2.f;
    }
    std::memset(pages.host(1), 0xff, outBytes);
    VkDescriptorBufferInfo in{pages.buffer(0), 0, VK_WHOLE_SIZE};
    VkDescriptorBufferInfo out{pages.buffer(1), 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet writes[] = {
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &acc, set, 0, 0, 1,
         bindings[0].descriptorType},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1,
         bindings[1].descriptorType, nullptr, &in},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 2, 0, 1,
         bindings[2].descriptorType, nullptr, &out}};
    vkUpdateDescriptorSets(device, 3, writes, 0, nullptr);
    begin();
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1,
                            &set, 0, nullptr);
    vkCmdDispatch(cb, 8, 1, 1);
    VkMemoryBarrier visible{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                            VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &visible, 0, nullptr,
                         0, nullptr);
    VK(vkEndCommandBuffer(cb));
    VK(pages.submit(queue, cb));
    VK(pages.wait(15000000000ULL));
    const auto *dst = static_cast<const U *>(pages.host(1));
    U hits = 0;
    for (U k=0; k<count; ++k) {
      if (dst[k] != ((control && (k & 1)) ? 0u : 2u))
        throw std::runtime_error("part " + std::to_string(part) + " index " +
                                 std::to_string(k) + " observed " + std::to_string(dst[k]));
      hits += (dst[k] == 2);
    }
    require(!pages.evict(1) && !pages.evict(0) && !pages.used(), "eviction");
    require(!pages.discard(0, a, inBytes) && !pages.discard(1, b, outBytes),
            "decommit");
    std::cout << "part=" << part << " control=" << control << " hits=" << hits
              << " miss=" << count-hits << " resident=" << pages.used() << std::endl;
  };
  pass(parts-1, true);
  U n = full ? parts : 1;
  for (U i = 0; i < n; ++i) pass(parts-1-i, false);
  vkDestroyPipeline(device, pipe, nullptr);
  vkDestroyShaderModule(device, ci.stage.module, nullptr);
  vkDestroyPipelineLayout(device, layout, nullptr);
  vkDestroyDescriptorPool(device, descriptors, nullptr);
  vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
  std::cout << "PASS paged abi=" << sizeof(void*)*8 << " map=15 seed=1614676838"
            << " shader=12 parts=" << n << " checked=" << uint64_t(count)*n << std::endl;
}

int main(int argc, char **argv) try {
  require(argc == 2 && (string(argv[1]) == "sample" || string(argv[1]) == "full"),
          "rays sample|full");
  Lab lab;
  lab.run(string(argv[1]) == "full");
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << std::endl;
  return 1;
}
