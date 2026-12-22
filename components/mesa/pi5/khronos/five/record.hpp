// SPDX-License-Identifier: MIT
// Include only when compiling the no-device trace program.
#include <cstdio>
#include <vulkan/vulkan.h>

template<typename Fn, typename... Args>
auto record_allocation(const char *label, Fn fn, Args... args) {
    std::printf("OPEN %s\n",label);
    auto status=fn(args...);
    std::printf("CLOSE %s %d\n",label, int(status));
    return status;
}

#define vkAllocateMemory(...) record_allocation("buffer",vkAllocateMemory,__VA_ARGS__)
#define vkCreateDescriptorPool(...) record_allocation("pool",vkCreateDescriptorPool,__VA_ARGS__)
#define vkAllocateDescriptorSets(...) record_allocation("set",vkAllocateDescriptorSets,__VA_ARGS__)
