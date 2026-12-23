// SPDX-License-Identifier: MIT
// ARM64 no-device test. Resolve through the Vulkan loader, never directly through the ICD.
#include <vulkan/vulkan.h>
#include <link.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "PROVIDER_REFUSED %d %s\n", __LINE__, #c); return 1; } } while (0)

struct Identity {
    struct stat wanted{};
    unsigned matches = 0;
    static int count(dl_phdr_info *info, size_t, void *data) {
        auto &self = *static_cast<Identity *>(data);
        struct stat found{};
        if (info->dlpi_name && *info->dlpi_name && stat(info->dlpi_name, &found) == 0 &&
            found.st_dev == self.wanted.st_dev && found.st_ino == self.wanted.st_ino)
            ++self.matches;
        return 0;
    }
    bool mapped(const char *path) {
        if (stat(path, &wanted) || !S_ISREG(wanted.st_mode)) return false;
        matches = 0;
        dl_iterate_phdr(count, this);
        return matches == 1;
    }
};

int main(int argc, char **argv) {
    CHECK(argc == 5);
    struct stat st{};
    CHECK(syscall(SYS_newfstatat, AT_FDCWD, "/dev/dri", &st, AT_SYMLINK_NOFOLLOW) < 0 && errno == ENOENT);
    CHECK(getenv("VK_DRIVER_FILES") && !strcmp(getenv("VK_DRIVER_FILES"), argv[1]));
    for (auto key : {"VK_ICD_FILENAMES", "VK_ADD_DRIVER_FILES", "V3DV_RT",
                     "MESA_VK_VERSION_OVERRIDE", "MESA_EXTENSION_OVERRIDE"})
        CHECK(!getenv(key));
    Identity id;
    CHECK(id.mapped(argv[2]) && !id.mapped(argv[3]));
    CHECK(getenv("LD_PRELOAD") && id.mapped(getenv("LD_PRELOAD")));
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_4;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    VkInstance instance{};
    const VkResult result = vkCreateInstance(&info, nullptr, &instance);
    if (!strcmp(argv[4], "absent")) {
        CHECK(result == VK_ERROR_INCOMPATIBLE_DRIVER && !instance && !id.mapped(argv[3]));
        std::puts("ABSENT_ICD_OK");
        return 0;
    }
    CHECK(result == VK_SUCCESS && instance);
    const bool matched = id.mapped(argv[3]);
    if (!strcmp(argv[4], "mismatch")) {
        vkDestroyInstance(instance, nullptr);
        CHECK(!matched);
        std::puts("WRONG_PROVIDER_REJECTED");
        return 0;
    }
    CHECK(!strcmp(argv[4], "present") && matched);
    uint32_t count = 1;
    VkPhysicalDevice pd{};
    CHECK(vkEnumeratePhysicalDevices(instance, &count, &pd) == VK_SUCCESS && count == 1 && pd);
    VkPhysicalDeviceProperties p{};
    vkGetPhysicalDeviceProperties(pd, &p);
    CHECK(p.vendorID == 0x14e4 && !strcmp(p.deviceName, "V3D 7.1.10.2"));
    CHECK(p.apiVersion == VK_MAKE_API_VERSION(0, 1, 4, 370));
    CHECK(vkEnumerateDeviceExtensionProperties(pd, nullptr, &count, nullptr) == VK_SUCCESS);
    CHECK(count && count < 1024);
    std::vector<VkExtensionProperties> exts(count);
    CHECK(vkEnumerateDeviceExtensionProperties(pd, nullptr, &count, exts.data()) == VK_SUCCESS);
    bool ray = false, host = false;
    for (const auto &e : exts) {
        ray |= !strcmp(e.extensionName, VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME);
        host |= !strcmp(e.extensionName, VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME);
    }
    CHECK(ray && !host);
    unsigned char empty[VK_UUID_SIZE]{};
    CHECK(memcmp(p.pipelineCacheUUID, empty, VK_UUID_SIZE));
    std::printf("PROVIDER_OK api=1.4.370 ray=1 host=0 submissions=0 cache_uuid=");
    for (auto b : p.pipelineCacheUUID) std::printf("%02x", unsigned(b));
    std::puts("");
    vkDestroyInstance(instance, nullptr);
}
