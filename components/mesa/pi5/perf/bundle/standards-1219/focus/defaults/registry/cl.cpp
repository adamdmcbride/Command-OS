// SPDX-License-Identifier: MIT
#include <algorithm>
// OpenCL discovery only. No context, execution or device changes.
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <cstdio>
#include <cstring>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

static void check(bool ok, const char *reason) {
    if (!ok)
        throw std::runtime_error(reason);
}
static cl_device_id gpu;
static std::string info(cl_device_info prop) {
    size_t n = 0;
    check(clGetDeviceInfo(gpu, prop, 0, nullptr, &n) == CL_SUCCESS && n && n <= 1048576, "size");
    std::vector<char> buf(n);
    check(clGetDeviceInfo(gpu, prop, n, buf.data(), nullptr) == CL_SUCCESS && buf.back() == 0 &&
              std::strlen(buf.data()) == n - 1,
          "string");
    return buf.data();
}
template <typename T> static T scalar(cl_device_info prop) {
    T value{};
    size_t size = 0;
    check(clGetDeviceInfo(gpu, prop, sizeof value, &value, &size) == CL_SUCCESS &&
              size == sizeof value,
          "scalar");
    return value;
}
int main() try {
    cl_platform_id platform{};
    cl_uint count = 0;
    check(clGetPlatformIDs(1, &platform, &count) == CL_SUCCESS && count == 1, "platform count");
    char name[256]{};
    check(clGetPlatformInfo(platform, CL_PLATFORM_NAME, sizeof name, name, nullptr) == CL_SUCCESS &&
              std::string(name) == "rusticl",
          "platform");
#ifdef CPU_REFERENCE
    check(clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, 1, &gpu, &count) == CL_SUCCESS &&
              count == 1 && info(CL_DEVICE_NAME).find("llvmpipe") == 0,
          "software reference");
#else
    check(clGetDeviceIDs(platform, CL_DEVICE_TYPE_GPU, 1, &gpu, &count) == CL_SUCCESS &&
              count == 1 && info(CL_DEVICE_NAME) == "V3D 7.1.10.2",
          "V3D identity");
#endif
    auto version = info(CL_DEVICE_VERSION);
    std::fprintf(stderr, "%s %s %s %s\n", name, info(CL_DEVICE_NAME).c_str(), version.c_str(),
                 info(CL_DRIVER_VERSION).c_str());
    check(version.find("OpenCL 3.") == 0 && scalar<cl_bool>(CL_DEVICE_COMPILER_AVAILABLE),
          "version/compiler");
#ifndef CPU_REFERENCE
    check(version.find("OpenCL 3.1 ") == 0, "expected OpenCL 3.1");
#endif
    std::set<std::string> extensions;
    std::istringstream list(info(CL_DEVICE_EXTENSIONS));
    for (std::string ext; list >> ext;) {
        check(ext.find("cl_") == 0 && extensions.insert(ext).second, "extension");
    }
    check(!extensions.empty(), "empty extension list");
    std::ostringstream rows;
    size_t bytes = 0;
    check(clGetPlatformInfo(platform, CL_PLATFORM_EXTENSIONS, 0, nullptr, &bytes) == CL_SUCCESS &&
              bytes && bytes <= 1048576,
          "platform extension size");
    std::vector<char> text(bytes);
    check(clGetPlatformInfo(platform, CL_PLATFORM_EXTENSIONS, bytes, text.data(), nullptr) ==
                  CL_SUCCESS &&
              text.back() == 0 && std::strlen(text.data()) == bytes - 1,
          "platform extension string");
    std::istringstream platformList(text.data());
    std::set<std::string> platformNames;
    for (std::string ext; platformList >> ext;) {
        check(ext.find("cl_") == 0 && platformNames.insert(ext).second, "platform extension");
        rows << "opencl\tplatform\t" << ext << "\t1\n";
    }
    rows << "opencl\tproperty\tCL_PLATFORM_EXTENSION_COUNT\t" << platformNames.size() << "\n";
    for (auto &ext : extensions)
        rows << "opencl\textension\t" << ext << "\t1\n";
    for (auto prop : {CL_DEVICE_OPENCL_C_FEATURES, CL_DEVICE_EXTENSIONS_WITH_VERSION,
                      CL_DEVICE_ILS_WITH_VERSION}) {
        size_t n{};
        check(clGetDeviceInfo(gpu, prop, 0, nullptr, &n) == CL_SUCCESS &&
                  n % sizeof(cl_name_version) == 0 && n <= 1048576,
              "feature list size");
        std::vector<cl_name_version> items(n / sizeof(cl_name_version));
        if (n)
            check(clGetDeviceInfo(gpu, prop, n, items.data(), nullptr) == CL_SUCCESS, "features");
        std::set<std::string> actual;
        for (const auto &f : items) {
            check(std::memchr(f.name, 0, sizeof f.name) && *f.name &&
                      !std::strpbrk(f.name, "\t\r\n "),
                  "name");
            actual.insert(f.name);
            if (prop != CL_DEVICE_EXTENSIONS_WITH_VERSION)
                rows << "opencl\t" << (prop == CL_DEVICE_OPENCL_C_FEATURES ? "language" : "il")
                     << "\t" << f.name << "\t" << f.version << "\n";
        }
        if (prop == CL_DEVICE_EXTENSIONS_WITH_VERSION)
            check(actual == extensions, "inconsistent extensions");
    }
#define LIMIT(type, field) rows << "opencl\tproperty\t" #field "\t" << scalar<type>(field) << "\n"
    LIMIT(cl_device_svm_capabilities, CL_DEVICE_SVM_CAPABILITIES);
    LIMIT(cl_device_atomic_capabilities, CL_DEVICE_ATOMIC_MEMORY_CAPABILITIES);
    LIMIT(cl_device_atomic_capabilities, CL_DEVICE_ATOMIC_FENCE_CAPABILITIES);
    LIMIT(cl_bool, CL_DEVICE_IMAGE_SUPPORT);
    LIMIT(cl_uint, CL_DEVICE_IMAGE_PITCH_ALIGNMENT);
    LIMIT(cl_uint, CL_DEVICE_IMAGE_BASE_ADDRESS_ALIGNMENT);
    LIMIT(cl_uint, CL_DEVICE_MAX_NUM_SUB_GROUPS);
    LIMIT(cl_bool, CL_DEVICE_NON_UNIFORM_WORK_GROUP_SUPPORT);
    LIMIT(size_t, CL_DEVICE_MAX_WORK_GROUP_SIZE);
    LIMIT(cl_command_queue_properties, CL_DEVICE_QUEUE_ON_DEVICE_PROPERTIES);
    LIMIT(cl_bool, CL_DEVICE_PIPE_SUPPORT);
#undef LIMIT
    auto out = rows.str();
    out += "opencl\tend\topencl\t" + std::to_string(std::count(out.begin(), out.end(), (char)10)) +
           "\n";
    check(std::fwrite(out.data(), 1, out.size(), stdout) == out.size() && !std::fflush(stdout),
          "write");
    return 0;
} catch (const std::exception &e) {
    std::fprintf(stderr, "OpenCL enumeration stopped at %s\n", e.what());
    return 1;
}
