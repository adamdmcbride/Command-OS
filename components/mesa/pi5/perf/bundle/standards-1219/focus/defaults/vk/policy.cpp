#include <initializer_list>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "v3dv_userptr.h"
#define ASSERT_OK(x) do { if (!(x)) { std::fprintf(stderr, "REFUSED line %d\n", __LINE__); return 1; } } while (0)

int main() {
    unsigned cases = 0;
    for (const auto page : { -1L, 0L, 4095L, 4096L, 8192L, 12288L, 16384L, 65536L }) {
        const auto expected = page == 4096 || page == 8192 || page == 16384 || page == 65536;
        ASSERT_OK(v3dv_host_alignment(page) == (expected ? VkDeviceSize(page) : 0));
    }
    for (int kernel = 0; kernel <= 1; ++kernel) {
        for (unsigned usage = 1; usage < 512; ++usage) {
            const bool possible = kernel && !(usage & VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
            ASSERT_OK(v3dv_host_buffer_supported(kernel, usage) == possible);
            for (const VkExternalMemoryHandleTypeFlags flags : {0u, 1u, 128u, 129u, 256u, 512u}) {
                constexpr VkExternalMemoryHandleTypeFlags host = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
                ASSERT_OK(v3dv_host_buffer_match(kernel, usage, flags) == (possible && flags == host));
                ++cases;
            }
        }
    }
    std::printf("POLICY_OK page_cases=8 usage_handle_cases=%u submitted=0\n", cases);
}
