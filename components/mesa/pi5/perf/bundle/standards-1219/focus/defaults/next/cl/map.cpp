// SPDX-License-Identifier: MIT
// Exercise the unchanged ELF observer on a developer fixture. No device calls.
#define main protected_main
#include "device-default.cpp"
#undef main

int main(int argc, char** argv) {
    struct stat s{};
    REQUIRE(argc == 2 && geteuid() == 0 && lstat("/dev/dri",&s) == -1 && errno == ENOENT);
    environment();
    only_file(vendors,"rusticl.icd");
    Mappings first{}, after{};
    for (size_t i=0;i<object_count;++i) {
        REQUIRE(!stat(objects[i],&first.pins[i]));
        after.pins[i] = first.pins[i];
    }
    first.verify(false);
    cl_uint count=0;
    cl_platform_id platform=nullptr;
    CHECK(clGetPlatformIDs(1,&platform,&count));
    REQUIRE(count == 1 && platform);
    char name[80]{};
    CHECK(clGetPlatformInfo(platform, CL_PLATFORM_NAME, sizeof name, name,nullptr));
    REQUIRE(!std::strcmp(name,"rusticl"));
    cl_uint devices=0;
    REQUIRE(clGetDeviceIDs(platform,CL_DEVICE_TYPE_ALL,0,nullptr,&devices)==CL_DEVICE_NOT_FOUND && !devices);
    if (std::strcmp(argv[1],"clean")) {
        char *end=nullptr;
        auto index=std::strtoul(argv[1],&end,10);
        REQUIRE(end && !*end && index<object_count);
        ++after.pins[index].st_ino;
        std::fprintf(stderr,"CHANGED_PIN %lu\n",index);
    }
    after.verify(true);
    std::puts("ABI_OBSERVER_PASS loader=1 installed_objects=9 devices=0");
}
