// SPDX-License-Identifier: MIT
#pragma once
#include "observer.hpp"
#include <limits.h>
#include <poll.h>

namespace grouping {
using namespace reset78;
#ifdef GROUP_GRID
constexpr unsigned lastStep = 12;
#else
constexpr unsigned lastStep = 38;
#endif

// The independent parent verifies checksums, ICD, loader, and live mappings.
// Recheck the driver's executable mapping and pinned identity at each boundary.
struct Session {
    std::string path;
    struct stat library{};
    std::optional<Client> logical;
    U original = 0, baseline = 0, last = 0, end = 0;
    unsigned next = 0;
    bool open(const char *file) {
        struct stat st{};
        char actual[PATH_MAX]{};
        const char *icd = std::getenv("VK_DRIVER_FILES");
        if (!file || *file != '/' || !realpath(file, actual) || strcmp(file, actual) || !icd ||
            icd[0] != '/' || std::strchr(icd, ':') || lstat(file, &library) ||
            !S_ISREG(library.st_mode) || (library.st_mode & 0022) || access(file, W_OK) == 0 ||
            !getuid() || getuid() != geteuid() || getgid() != getegid() ||
            lstat("/dev/dri/renderD128", &st) || !S_ISCHR(st.st_mode) ||
            st.st_rdev != makedev(226, 128))
            return false;
        for (auto key : {"LD_PRELOAD", "LD_AUDIT", "VK_ICD_FILENAMES", "VK_ADD_DRIVER_FILES",
                         "VK_DRIVER_FILES_OVERRIDE", "VK_INSTANCE_LAYERS", "VK_LAYER_PATH",
                         "MESA_VK_DEVICE_SELECT", "MESA_VK_VERSION_OVERRIDE", "V3D_DEBUG"})
            if (std::getenv(key))
                return false;
        path = file;
        return true;
    }
    bool mapped() const {
        struct stat st{};
        if (lstat(path.c_str(), &st) || st.st_dev != library.st_dev ||
            st.st_ino != library.st_ino || st.st_size != library.st_size ||
            st.st_mode != library.st_mode)
            return false;
        std::ifstream maps("/proc/self/maps");
        bool found = false;
        for (std::string row; std::getline(maps, row);) {
            unsigned maj = 0, min = 0;
            unsigned long long ino = 0;
            char perms[5]{};
            int offset = 0;
            if (sscanf(row.c_str(), "%*s %4s %*s %x:%x %llu %n", perms, &maj, &min, &ino,
                       &offset) != 4)
                return false;
            if (!strcmp(perms, "r-xp") && ino == st.st_ino && maj == major(st.st_dev) &&
                min == minor(st.st_dev)) {
                if (offset <= 0 || path != row.c_str() + offset)
                    return false;
                found = true;
            }
        }
        return found && maps.eof() && !maps.bad();
    }
    static std::optional<U> ticks(const Client &c) {
        std::ifstream in("/proc/thread-self/fdinfo/" + std::to_string(c.fd));
        return clear_observer::read_compute(in, c.number);
    }
    bool observe(unsigned index) {
        if (index != next || index > lastStep || !mapped())
            return false;
        Kernel k{};
        auto s = sample(k);
        if (!s || !k.before || !s->begin_us || s->begin_us < end || s->end_us < s->begin_us ||
            s->global_before || s->attributed || s->global_after)
            return false;
        auto c = *k.before;
        auto ns = ticks(c);
        if (!ns || !live(c, k.why))
            return false;
        if (index == 0) {
            if (physical)
                return false;
            physical = c;
            original = *ns;
        } else {
            if (!physical || physical->number == c.number || !live(*physical, k.why) ||
                ticks(*physical) != original)
                return false;
            if (index == 1) {
                logical = c;
                baseline = *ns;
            } else if (!logical || c.number != logical->number || c.aliases != logical->aliases ||
                       *ns < last || (index == lastStep && *ns <= baseline))
                return false;
            last = *ns;
        }
        end = s->end_us;
        ++next;
        return std::printf("DRM %u %llu %d %zu %llu %llu %llu 0/0/0\n", index,
                           (unsigned long long)c.number, c.fd, c.aliases.size(),
                           (unsigned long long)s->begin_us, (unsigned long long)s->end_us,
                           (unsigned long long)*ns) > 0 &&
               std::fflush(stdout) == 0;
    }
};

inline bool identity(VkPhysicalDevice gpu, const VkPhysicalDeviceProperties &props) {
    VkPhysicalDeviceDrmPropertiesEXT drm{};
    drm.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRM_PROPERTIES_EXT;
    VkPhysicalDeviceDriverProperties driver{};
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    driver.pNext = &drm;
    VkPhysicalDeviceProperties2 p{};
    p.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    p.pNext = &driver;
    vkGetPhysicalDeviceProperties2(gpu, &p);
    return props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU &&
           props.vendorID == 0x14e4 && !strcmp(props.deviceName, "V3D 7.1.10.2") &&
           props.apiVersion == VK_MAKE_API_VERSION(0, 1, 4, 370) &&
           !strcmp(driver.driverName, "V3DV Mesa") &&
           !strcmp(driver.driverInfo, "Mesa 27.0.0-devel (git-5040b58efe)") && drm.hasRender &&
           drm.renderMajor == 226 && drm.renderMinor == 128;
}
} // namespace grouping
