// SPDX-License-Identifier: MIT
// Classify the exact Vulkan method with deterministic return codes.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
struct Fence { unsigned vk_fence; };
struct FenceID { std::uintptr_t id; };
enum VkResult { VK_SUCCESS = 0, VK_NOT_READY = 1, VK_ERROR_DEVICE_LOST = -4,
                VK_ERROR_OUT_OF_HOST_MEMORY = -1 };
static unsigned requests, errors;
static VkResult next;
static VkResult vkGetFenceStatus(unsigned device, unsigned fence) {
    if (device!=17 || fence!=29) std::abort();
    ++requests;
    return next;
}
struct RenderingDeviceDriverVulkan {
    unsigned vk_device=17;
    bool fence_is_signaled(FenceID);
};
#define ERR_FAIL_COND_V_MSG(cond, value, msg) do { if (cond) { ++errors; return value; } } while (false)
#include "method.inc"
#undef ERR_FAIL_COND_V_MSG
int main() {
    RenderingDeviceDriverVulkan d;
    Fence f{29};
    const FenceID id{reinterpret_cast<std::uintptr_t>(&f)};
    const VkResult results[]={VK_NOT_READY,VK_NOT_READY,VK_SUCCESS,VK_SUCCESS,
                              VK_ERROR_DEVICE_LOST,VK_ERROR_OUT_OF_HOST_MEMORY};
    for (auto code:results) {
        next=code;
        if (d.fence_is_signaled(id)!=(code==VK_SUCCESS)) return 1;
    }
    if (requests!=6 || errors!=2 || f.vk_fence!=29) return 2;
    std::puts("STATUS_PASS probes=6 ready=2 pending=2 errors=2");
}
