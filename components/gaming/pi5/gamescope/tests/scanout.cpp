// Compile the selected Gamescope source block directly. Only the backend
// and Vulkan format query are simulated. See the Intel Gamescope README.
#include <drm_fourcc.h>
#include <vulkan/vulkan_core.h>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <vector>

using List = std::vector<uint64_t>;
constexpr uint64_t linearId = DRM_FORMAT_MOD_LINEAR;
constexpr uint64_t tiled = 8, other = 9, unsupported = 10, denied = 11, fatal = 12;
struct Log {
    void infof(const char *, uint32_t) {}
    void errorf(const char *, uint32_t) {}
} vk_log;
void vk_errorf(VkResult, const char *) {}

struct Trial {
    List offered, queried, modifiers;
    bool allowLinear, requireTransferRetry;
    Trial *GetBackend() { return this; }
    std::span<const uint64_t> GetSupportedModifiers(uint32_t) { return offered; }
    VkResult getModifierProps(const VkImageCreateInfo *info, uint64_t id,
                              VkExternalImageFormatProperties *properties) {
        queried.push_back(id);
        if (id == fatal) return VK_ERROR_OUT_OF_HOST_MEMORY;
        if (id == unsupported || (id == linearId && !allowLinear) ||
            (requireTransferRetry && (info->usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)))
            return VK_ERROR_FORMAT_NOT_SUPPORTED;
        if (id != denied)
            properties->externalMemoryProperties.externalMemoryFeatures =
                VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT;
        return VK_SUCCESS;
    }
    bool choose(bool forceLinear) {
        VkResult res{};
        VkImageCreateInfo imageInfo{};
        imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        uint32_t drmFormat = DRM_FORMAT_XRGB8888;
        struct { bool bLinear, bTransferSrc; } flags{forceLinear, requireTransferRetry};
#include "modifier-selection.inc"
        return true;
    }
};

int main() {
    int count = 0;
    auto test = [&](List offer, List queries, List selected, bool linearOK = true,
                    bool force = false, bool retry = false) {
        Trial t{offer, {}, {}, linearOK, retry};
        ++count;
        bool ok = t.choose(force);
        if (ok != !selected.empty() || t.queried != queries || (ok && t.modifiers != selected)) {
            std::cerr << "Wrong selection or query order in case " << count << '\n';
            std::exit(1);
        }
    };
    test({}, {linearId}, {linearId});
    test({}, {linearId}, {}, false);
    test({tiled, other}, {tiled, other}, {tiled, other});
    test({unsupported, tiled, denied}, {unsupported, tiled, denied}, {tiled});
    test({unsupported}, {unsupported, linearId}, {linearId});
    test({denied}, {denied, linearId}, {linearId});
    test({denied}, {denied, linearId}, {}, false);
    test({tiled}, {linearId}, {linearId}, true, true);
    test({tiled}, {linearId}, {}, false, true);
    test({fatal}, {fatal}, {});
    test({tiled, fatal}, {tiled, fatal}, {});
    test({linearId, tiled}, {linearId, tiled}, {linearId, tiled});
#ifdef ANATASE
    test({tiled}, {tiled, tiled}, {tiled}, true, false, true);
    test({denied}, {denied, denied, linearId}, {linearId}, true, false, true);
#else
    test({linearId, denied}, {linearId, denied}, {}, false);
#endif
    std::cout << "PASS " << count << " scanout modifier cases\n";
}
