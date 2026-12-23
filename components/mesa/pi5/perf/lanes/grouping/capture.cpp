// SPDX-License-Identifier: MIT
// Only for the private, single-threaded fixed benchmark in a device-free guest.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>
#include <vulkan/vulkan_core.h>
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkCreateShaderModule(VkDevice dev,
                                                               const VkShaderModuleCreateInfo *p,
                                                               const VkAllocationCallbacks *a,
                                                               VkShaderModule *s) {
    static unsigned i = 0;
    auto f = (PFN_vkCreateShaderModule)dlsym(RTLD_NEXT, "vkCreateShaderModule");
    if (!f || !p || access("/dev/dri", F_OK) == 0 || errno != ENOENT || p->codeSize > 65536 ||
        i >= 2)
        std::_Exit(82);
    char name[32];
    snprintf(name, sizeof name, "code%u.spv", i++);
    FILE *o = fopen(name, "wbx");
    if (!o || fwrite(p->pCode, 1, p->codeSize, o) != p->codeSize || fclose(o))
        std::_Exit(83);
    return f(dev, p, a, s);
}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkCreateComputePipelines(
    VkDevice d, VkPipelineCache c, uint32_t n, const VkComputePipelineCreateInfo *p,
    const VkAllocationCallbacks *a, VkPipeline *r) {
    auto f = (PFN_vkCreateComputePipelines)dlsym(RTLD_NEXT, "vkCreateComputePipelines");
    if (!f)
        std::_Exit(84);
    for (uint32_t i = 0; i < n; i++) {
        auto &st = p[i].stage;
        auto s = st.pSpecializationInfo;
        fprintf(stderr, "STAGE %s flags=%u,%u\n", st.pName, st.flags, p[i].flags);
        if (s)
            for (uint32_t j = 0; j < s->mapEntryCount; j++) {
                auto x = s->pMapEntries[j];
                uint32_t v;
                if (x.size != 4 || size_t(x.offset) + 4 > s->dataSize)
                    std::_Exit(85);
                memcpy(&v, (const char *)s->pData + x.offset, 4);
                fprintf(stderr, "SPEC %u=%u\n", x.constantID, v);
            }
    }
    return f(d, c, n, p, a, r);
}
