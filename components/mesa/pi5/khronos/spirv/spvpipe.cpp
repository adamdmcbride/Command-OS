// spvpipe: feeds SPIR-V modules to the Vulkan driver and builds a real pipeline for each.
// Usage: spvpipe <stage> file.spv...   (stage: comp|vert|frag|geom|tesc|tese|auto)
// One line per file: "PASS|FAIL|SKIP <file> <reason>". A pass means the driver compiled a full pipeline.
// Vertex: pipeline with rasterizer discard. Fragment: paired with a built-in vertex shader and
// 8 RGBA32F colour attachments (dynamic rendering). Geometry: paired with the built-in vertex shader.
// SPDX-License-Identifier: MIT
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "reflected.hpp"

static VkDevice dev; static VkPhysicalDevice pd;
static VkPhysicalDeviceFeatures feats;

// Minimal vertex shader from vs_min.vert: glslangValidator -V --target-env vulkan1.0 --vn vs_min
#include "vs_min.h"

static VkShaderModule mod(const uint32_t *c, size_t n, VkResult *r) {
  VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, 0, 0, n, c };
  VkShaderModule m = VK_NULL_HANDLE; *r = vkCreateShaderModule(dev, &ci, 0, &m); return m;
}

static int run_comp(VkShaderModule m, const char *nm, VkPipelineLayout l, char *why) {
  VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
  ci.stage = (VkPipelineShaderStageCreateInfo){ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, nm };
  ci.layout = l; VkPipeline p;
  VkResult r = vkCreateComputePipelines(dev, 0, 1, &ci, 0, &p);
  if (r) { sprintf(why, "vkCreateComputePipelines=%d", r); return 0; }
  vkDestroyPipeline(dev, p, 0); return 1;
}

static int run_gfx(VkShaderModule vs, const char *vn, VkShaderModule fs, const char *fn,
                   VkShaderModule gs, const char *gn, VkPipelineLayout l, char *why) {
  VkPipelineShaderStageCreateInfo st[3]; int ns = 0;
  st[ns++] = (VkPipelineShaderStageCreateInfo){ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, vn };
  if (gs) st[ns++] = (VkPipelineShaderStageCreateInfo){ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_GEOMETRY_BIT, gs, gn };
  if (fs) st[ns++] = (VkPipelineShaderStageCreateInfo){ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, fn };
  VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
  VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, 0, 0, gs ? VK_PRIMITIVE_TOPOLOGY_POINT_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
  VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, 0, 0, 1, 0, 1, 0 };
  VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
  rs.rasterizerDiscardEnable = fs ? VK_FALSE : VK_TRUE; rs.lineWidth = 1;
  VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, 0, 0, VK_SAMPLE_COUNT_1_BIT };
  VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
  VkPipelineColorBlendAttachmentState ba[8] = {0}; for (int i = 0; i < 8; i++) ba[i].colorWriteMask = 0xf;
  VkFormat cf[8]; for (int i = 0; i < 8; i++) cf[i] = VK_FORMAT_R32G32B32A32_SFLOAT;
  VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, 0, 0, 0, VK_LOGIC_OP_CLEAR, fs ? 8u : 0u, ba };
  VkDynamicState dy[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
  VkPipelineDynamicStateCreateInfo dsi = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, 0, 0, 2, dy };
  VkPipelineRenderingCreateInfo ri = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, 0, 0, fs ? 8u : 0u, cf, VK_FORMAT_D32_SFLOAT, VK_FORMAT_UNDEFINED };
  VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri, 0, static_cast<uint32_t>(ns), st, &vi, &ia, 0, &vp, &rs, &ms, &ds, &cb, &dsi, l };
  VkPipeline p; VkResult r = vkCreateGraphicsPipelines(dev, 0, 1, &ci, 0, &p);
  if (r) { sprintf(why, "vkCreateGraphicsPipelines=%d", r); return 0; }
  vkDestroyPipeline(dev, p, 0); return 1;
}

int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage: spvpipe stage files...\n"); return 2; }
  VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, 0, "spvpipe", 1, 0, 0, VK_API_VERSION_1_3 };
  VkInstanceCreateInfo ii = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, 0, 0, &ai };
  VkInstance in; if (vkCreateInstance(&ii, 0, &in)) { puts("ERROR instance"); return 1; }
  uint32_t n = 1;
  if (vkEnumeratePhysicalDevices(in, &n, &pd) != VK_SUCCESS || n != 1) {
    vkDestroyInstance(in, nullptr);
    puts("ERROR require one selected physical device");
    return 1;
  }
  VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(pd, &pp);
  fprintf(stderr, "device %s api %u.%u\n", pp.deviceName, VK_API_VERSION_MAJOR(pp.apiVersion), VK_API_VERSION_MINOR(pp.apiVersion));
  if (pp.apiVersion < VK_API_VERSION_1_3) {
    vkDestroyInstance(in, nullptr);
    puts("ERROR need Vulkan 1.3 for this harness");
    return 1;
  }
  // Enable every core feature and the 1.1/1.2/1.3 feature structs the device reports.
  VkPhysicalDeviceVulkan13Features f13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
  VkPhysicalDeviceVulkan12Features f12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13 };
  VkPhysicalDeviceVulkan11Features f11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12 };
  VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11 };
  vkGetPhysicalDeviceFeatures2(pd, &f2); feats = f2.features;
  float pr = 1; VkDeviceQueueCreateInfo qi = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, 0, 0, 0, 1, &pr };
  VkDeviceCreateInfo di = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2, 0, 1, &qi };
  if (vkCreateDevice(pd, &di, 0, &dev)) { vkDestroyInstance(in, nullptr); puts("ERROR device"); return 1; }
  VkResult r; VkShaderModule vmin = mod(vs_min, sizeof vs_min, &r);
  if (r != VK_SUCCESS) {
    vkDestroyDevice(dev, nullptr);
    vkDestroyInstance(in, nullptr);
    puts("ERROR companion vertex shader");
    return 1;
  }
  const char *stages[] = {"vert", "tesc", "tese", "geom", "frag", "comp"};
  int pass = 0, fail = 0, skip = 0;
  for (int i = 2; i < argc; i++) {
    Module file;
    char why[160] = "";
    if (!file.read(argv[i])) { printf("FAIL %s invalid-or-ambiguous-module\n", argv[i]); fail++; continue; }
    auto em = file.model, ver = file.words[1];
    const char *nm = file.entry.c_str();
    if (em > 5) { printf("SKIP %s execution-model-%u\n", argv[i], em); skip++; continue; }
    if (strcmp(argv[1], "auto") && strcmp(argv[1], stages[em])) {
      printf("FAIL %s stage-mismatch\n", argv[i]); fail++; continue;
    }
    if (em == 1 || em == 2) { printf("SKIP %s tess-needs-pair\n", argv[i]); skip++; continue; }
    if (em == 3 && !feats.geometryShader) { printf("SKIP %s geometry-not-supported\n", argv[i]); skip++; continue; }
    if (em != 5 && (!f13.dynamicRendering || (em == 4 && pp.limits.maxColorAttachments < 8))) {
      printf("SKIP %s rendering-limits\n", argv[i]); skip++; continue;
    }
    Layout layout(dev);
    try {
      if (const char *why_skip = layout.prepare(file, pp.limits)) {
        printf("SKIP %s %s\n", argv[i], why_skip); skip++; continue;
      }
    } catch (const std::exception &e) {
      fprintf(stderr, "layout: %s\n", e.what());
      printf("FAIL %s layout\n", argv[i]); fail++; continue;
    }
    const auto l = layout.handle;
    VkShaderModule m = mod(file.words.data(), file.words.size()*4, &r); int ok = 0;
    if (r) sprintf(why, "vkCreateShaderModule=%d", r);
    else if (em == 5) ok = run_comp(m, nm, l, why);
    else if (em == 0) ok = run_gfx(m, nm, 0, 0, 0, 0, l, why);
    else if (em == 4) ok = run_gfx(vmin, "main", m, nm, 0, 0, l, why);
    else if (em == 3) ok = run_gfx(vmin, "main", 0, 0, m, nm, l, why);
    printf("%s %s spv%u.%u %s\n", ok ? "PASS" : "FAIL", argv[i], (ver >> 16) & 0xff, (ver >> 8) & 0xff, why);
    fflush(stdout); ok ? pass++ : fail++;
    if (r == VK_SUCCESS) vkDestroyShaderModule(dev, m, 0);
  }
  vkDestroyShaderModule(dev, vmin, nullptr);
  vkDestroyDevice(dev, nullptr);
  vkDestroyInstance(in, nullptr);
  printf("TOTAL pass %d fail %d skip %d\n", pass, fail, skip);
  return fail ? 1 : pass ? 0 : 2;
}
