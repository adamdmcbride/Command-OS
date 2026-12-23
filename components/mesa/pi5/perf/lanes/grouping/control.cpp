// SPDX-License-Identifier: MIT
// Isolate an optional request in a private no-device compiler replay only.
#include <vulkan/vulkan_core.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>
extern "C" VKAPI_ATTR VkResult VKAPI_CALL
vkCreateDevice(VkPhysicalDevice gpu, const VkDeviceCreateInfo *info,
               const VkAllocationCallbacks *alloc, VkDevice *result) {
    const auto mode = std::getenv("COMMAND_OFFLINE_COUNTER");
    if (!mode || (strcmp(mode,"retain") && strcmp(mode,"omit")) ||
        access("/dev/dri",F_OK)==0 || errno!=ENOENT || !info || !info->pEnabledFeatures)
        std::_Exit(79);
    auto real = reinterpret_cast<PFN_vkCreateDevice>(dlsym(RTLD_NEXT,"vkCreateDevice"));
    if (!real) std::_Exit(80);
    auto copy = *info;
    auto requested = *info->pEnabledFeatures;
    if (!strcmp(mode,"omit")) requested.pipelineStatisticsQuery=VK_FALSE;
    std::fprintf(stderr, "DIAGNOSTIC only stats=%u request=%u\n",
                 info->pEnabledFeatures->pipelineStatisticsQuery,requested.pipelineStatisticsQuery);
    copy.pEnabledFeatures=&requested;
    return real(gpu,&copy,alloc,result);
}
