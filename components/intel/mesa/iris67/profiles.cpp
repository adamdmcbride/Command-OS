// Exercise both image profiles against the same loader and physical device.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <vector>

static void require(bool ok, const char *what) {
  if (!ok)
    throw std::runtime_error(what);
}

int main(int argc, char **argv) try {
  require(argc == 2 && (!std::strcmp(argv[1], "compute") || !std::strcmp(argv[1], "graphics")),
          "expected graphics or compute");
  const bool compute = !std::strcmp(argv[1], "compute");
  if (compute)
    require(!setenv("HASVK_HSW_COMPUTE_IMAGES", "true", 1), "setenv");
  void *loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
  require(loader, "load Vulkan loader");
#define LOAD(f)                                                                                        \
  auto f = reinterpret_cast<PFN_##f>(dlsym(loader, #f));                                               \
  require(f, #f)
  LOAD(vkCreateInstance);
  LOAD(vkDestroyInstance);
  LOAD(vkEnumeratePhysicalDevices);
  LOAD(vkGetPhysicalDeviceProperties);
  LOAD(vkGetPhysicalDeviceFeatures2);
  LOAD(vkGetPhysicalDeviceImageFormatProperties);
  LOAD(vkGetPhysicalDeviceFormatProperties);
  LOAD(vkEnumerateDeviceExtensionProperties);
#undef LOAD
  VkApplicationInfo app{};
  app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.apiVersion = VK_API_VERSION_1_2;
  VkInstanceCreateInfo ci{};
  ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  ci.pApplicationInfo = &app;
  VkInstance instance{};
  require(vkCreateInstance(&ci, nullptr, &instance) == VK_SUCCESS, "create instance");
  uint32_t count = 1;
  VkPhysicalDevice gpu{};
  require(vkEnumeratePhysicalDevices(instance, &count, &gpu) == VK_SUCCESS && count == 1, "one device");
  VkPhysicalDeviceProperties p{};
  vkGetPhysicalDeviceProperties(gpu, &p);
  require(p.vendorID == 0x8086 && p.deviceID == 0x0a2e, "Iris 5100");
  VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT gpl{};
  gpl.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT;
  VkPhysicalDeviceFeatures2 features{};
  features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
  features.pNext = &gpl;
  vkGetPhysicalDeviceFeatures2(gpu, &features);
  require(gpl.graphicsPipelineLibrary, "GPL feature");
  require(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, nullptr) == VK_SUCCESS,
          "extension count");
  std::vector<VkExtensionProperties> exts(count);
  require(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, exts.data()) == VK_SUCCESS,
          "extensions");
  auto has = [&](const char *name) {
    for (const auto &ext : exts)
      if (!std::strcmp(ext.extensionName, name))
        return true;
    return false;
  };
  require(has("VK_KHR_pipeline_library") && has("VK_EXT_graphics_pipeline_library"), "GPL extensions");
  require(!has("VK_KHR_ray_tracing_pipeline"), "RT pipeline enabled by default");
  VkFormatProperties fmt{};
  vkGetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_B8G8R8A8_UNORM, &fmt);
  require(fmt.bufferFeatures & VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT, "BGRA storage buffer");
  const auto &l = p.limits;
  VkImageFormatProperties depth{};
  require(vkGetPhysicalDeviceImageFormatProperties(
              gpu, VK_FORMAT_D32_SFLOAT, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
              VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 0, &depth) == VK_SUCCESS,
          "D32");
  std::printf("%s %zu-bit %s Vulkan %u.%u.%u 2D=%u D32=%u depth=%x stencil=%x format=%x\n", argv[1],
              sizeof(void *) * 8, p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion),
              VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion),
              l.maxImageDimension2D, depth.maxExtent.width, l.framebufferDepthSampleCounts,
              l.framebufferStencilSampleCounts, depth.sampleCounts);
  require(l.maxImageDimension2D == (compute ? 16384U : 8192U), "image size");
  require(depth.maxExtent.width == l.maxImageDimension2D, "depth image size");
  for (auto mask :
       {l.framebufferDepthSampleCounts, l.framebufferStencilSampleCounts,
        l.sampledImageDepthSampleCounts, l.sampledImageStencilSampleCounts, depth.sampleCounts}) {
    require((mask & VK_SAMPLE_COUNT_4_BIT) && bool(mask & VK_SAMPLE_COUNT_8_BIT) == !compute,
            "depth/stencil sample counts");
  }
  vkDestroyInstance(instance, nullptr);
  dlclose(loader);
  std::puts("PROFILE_PASS");
} catch (const std::exception &e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
