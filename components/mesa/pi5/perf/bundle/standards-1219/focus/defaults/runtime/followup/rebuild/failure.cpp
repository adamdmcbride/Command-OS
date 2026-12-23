// SPDX-License-Identifier: MIT
// Offline-only single-program rebuild probe. Never part of the Pi payload.
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <sys/stat.h>
#include <link.h>
#include <cerrno>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "REFUSE %d %s\n",__LINE__, #x); return 1; } } while (0)

struct Mapping {
   const char *path;
   int hits = 0;
   static int observe(dl_phdr_info *obj, size_t, void *data) {
      auto &m = *static_cast<Mapping *>(data);
      struct stat wanted{}, found{};
      if (obj->dlpi_name && *obj->dlpi_name && !stat(m.path, &wanted) &&
          !stat(obj->dlpi_name, &found) && wanted.st_dev == found.st_dev &&
          wanted.st_ino == found.st_ino)
         ++m.hits;
      return 0;
   }
};
static bool mapped() {
   for (const char *path : {"/usr/lib/libOpenCL.so.1", "/run/command-cl31/driver.so",
                            "/libv3d_noop_drm_shim.so"}) {
      Mapping m{path};
      dl_iterate_phdr(Mapping::observe, &m);
      if (m.hits != 1) return false;
   }
   return true;
}

template<typename T>
static bool get(cl_device_id d, cl_device_info key, T &result) {
   size_t actual = 0;
   return !clGetDeviceInfo(d, key, sizeof(result), &result, &actual) && actual == sizeof(result);
}

// The three builds share a cl_program, context and device. A different
// name and signature on recovery make reusing the first executable visible.
constexpr char source[] = R"CLC(
#if STEP == 1
kernel void tagged(global uint *out, uint stamp) {
    uint i = (uint)get_global_id(0);
    out[4 + i] = (stamp << 24) | (i << 8) | ((i * 37u + stamp) & 255u);
}
#elif STEP == 2
kernel void aaa(global uint *out) { *out = 7u; }
kernel void mathcheck(global float *out, global float *in) {
   size_t i = get_global_id(0);
   out[i] = sin(in[i]) + erf(in[i]) + pow(fabs(in[i]), 0.75f);
}
#elif STEP == 3
kernel void recovered(global uint *out) { *out = 23u; }
#else
#error unexpected step
#endif
)CLC";

int main(int argc, char **) {
   REQUIRE(argc==1);
   REQUIRE(!setvbuf(stdout,nullptr,_IOLBF,0));
   struct stat st{};
   REQUIRE(lstat("/dev/dri",&st)<0 && errno==ENOENT);
   REQUIRE(getenv("OCL_ICD_VENDORS") && !strcmp(getenv("OCL_ICD_VENDORS"),"/run/command-cl31"));
   cl_platform_id platform{};cl_uint n=0;
   REQUIRE(!clGetPlatformIDs(1,&platform,&n) && n==1);
   char name[256]{};
   REQUIRE(!clGetPlatformInfo(platform,CL_PLATFORM_NAME,sizeof(name),name,nullptr) && !strcmp(name,"rusticl"));
   REQUIRE(!clGetPlatformInfo(platform,CL_PLATFORM_VENDOR,sizeof(name),name,nullptr) && !strcmp(name,"Mesa/X.org"));
   REQUIRE(!clGetPlatformInfo(platform,CL_PLATFORM_PROFILE,sizeof(name),name,nullptr) && !strcmp(name,"FULL_PROFILE"));
   REQUIRE(!clGetPlatformInfo(platform,CL_PLATFORM_VERSION,sizeof(name),name,nullptr) && !strncmp(name,"OpenCL 3.1 ",11));
   cl_device_id d{};
   REQUIRE(!clGetDeviceIDs(platform,CL_DEVICE_TYPE_ALL,1,&d,&n) && n==1);
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_NAME,sizeof(name),name,nullptr) && !strcmp(name,"V3D 7.1.10.2"));
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_VERSION,sizeof(name),name,nullptr) && !strncmp(name,"OpenCL 3.1 ",11));
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_PROFILE,sizeof(name),name,nullptr) && !strcmp(name,"FULL_PROFILE"));
   cl_device_type t=0;
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_TYPE,sizeof(t),&t,nullptr) && t==CL_DEVICE_TYPE_GPU);
   cl_uint vendor=0;
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_VENDOR_ID,sizeof(vendor),&vendor,nullptr) && vendor==0x14e4);
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_VENDOR,sizeof(name),name,nullptr) && !strcmp(name,"Broadcom"));
   cl_platform_id owner{};
   cl_device_device_enqueue_capabilities caps{};
   cl_bool available=0,compiler=0;
   REQUIRE(get(d,CL_DEVICE_PLATFORM,owner) && owner==platform);
   REQUIRE(get(d,CL_DEVICE_AVAILABLE,available) && available);
   REQUIRE(get(d,CL_DEVICE_COMPILER_AVAILABLE,compiler) && compiler);
   REQUIRE(get(d,CL_DEVICE_DEVICE_ENQUEUE_CAPABILITIES,caps) && (caps & CL_DEVICE_QUEUE_SUPPORTED));
   REQUIRE(mapped());
   cl_int err=0;
   auto ctx=clCreateContext(nullptr,1,&d,nullptr,nullptr,&err);REQUIRE(ctx && !err);
   REQUIRE(std::puts("INIT_OK platform=rusticl shim=V3D-7.1.10.2 mappings=3") >= 0);
   const char *code = source;
   auto p = clCreateProgramWithSource(ctx, 1, &code, nullptr, &err);
   REQUIRE(p && err == CL_SUCCESS);

   constexpr char failure[] = "Internal compilation error: constant buffer upload fence failed";
   const char *options[] = {"-cl-std=CL3.0 -DSTEP=1", "-cl-std=CL3.0 -DSTEP=2", "-cl-std=CL3.0 -DSTEP=3"};
   const char *names[] = {"tagged", "aaa", "mathcheck", "recovered"};
   for (unsigned step = 1; step <= 3; ++step) {
      const bool fail = step == 2;
      const char *expected = step == 1 ? "tagged" : "recovered";
      REQUIRE(std::printf("BUILD_START step=%u\n", step) > 0);
      const cl_int rc = clBuildProgram(p, 1, &d, options[step - 1], nullptr, nullptr);
      cl_build_status status{};
      size_t actual{};
      REQUIRE(!clGetProgramBuildInfo(p, d, CL_PROGRAM_BUILD_STATUS, sizeof(status), &status, &actual));
      REQUIRE(actual == sizeof(status));
      char log[4096]{};
      REQUIRE(!clGetProgramBuildInfo(p, d, CL_PROGRAM_BUILD_LOG, sizeof(log), log, &actual));
      REQUIRE(actual && actual <= sizeof(log) && !log[actual - 1] && std::strlen(log) + 1 == actual);
      REQUIRE(std::printf("BUILD step=%u rc=%d status=%d log=%s\n", step, int(rc), int(status), log) > 0);
      REQUIRE(rc == (fail ? CL_BUILD_PROGRAM_FAILURE : CL_SUCCESS));
      REQUIRE(status == (fail ? CL_BUILD_ERROR : CL_BUILD_SUCCESS));
      if (fail) REQUIRE(!std::strcmp(log, failure));
      else REQUIRE(!std::strstr(log, failure));

      // The enumeration count is cl_uint, the program-info count is size_t.
      cl_uint enumerated{};
      size_t count{};
      char published[128]{};
      const cl_int info_rc = fail ? CL_INVALID_PROGRAM_EXECUTABLE : CL_SUCCESS;
      REQUIRE(clCreateKernelsInProgram(p, 0, nullptr, &enumerated) == info_rc);
      if (!fail) REQUIRE(enumerated == 1);
      REQUIRE(clGetProgramInfo(p, CL_PROGRAM_NUM_KERNELS, sizeof(count), &count, &actual) == info_rc);
      if (!fail) REQUIRE(actual == sizeof(count) && count == 1);
      REQUIRE(clGetProgramInfo(p, CL_PROGRAM_KERNEL_NAMES, sizeof(published), published, &actual) == info_rc);
      if (!fail) REQUIRE(actual == std::strlen(expected) + 1 && !std::memcmp(published, expected, actual));

      for (const char *candidate : names) {
         err = CL_SUCCESS;
         auto k = clCreateKernel(p, candidate, &err);
         const cl_int wanted = fail ? CL_INVALID_PROGRAM_EXECUTABLE :
            (std::strcmp(candidate, expected) ? CL_INVALID_KERNEL_NAME : CL_SUCCESS);
         if (err != wanted || (k != nullptr) != (wanted == CL_SUCCESS)) {
            std::fprintf(stderr, "REFUSE step=%u kernel=%s rc=%d expected=%d created=%d\n",
                         step, candidate, int(err), int(wanted), int(k != nullptr));
            return 1;
         }
         if (!k) continue;
         cl_program parent{};
         cl_uint args{};
         REQUIRE(!clGetKernelInfo(k, CL_KERNEL_PROGRAM, sizeof(parent), &parent, &actual));
         REQUIRE(actual == sizeof(parent) && parent == p);
         REQUIRE(!clGetKernelInfo(k, CL_KERNEL_NUM_ARGS, sizeof(args), &args, &actual));
         REQUIRE(actual == sizeof(args) && args == (step == 1 ? 2u : 1u));
         REQUIRE(!clReleaseKernel(k));
      }
      REQUIRE(mapped());
      REQUIRE(std::printf("PUBLISHED step=%u name=%s\n", step, fail ? "none" : expected) > 0);
   }
   REQUIRE(!clReleaseProgram(p));
   REQUIRE(!clReleaseContext(ctx));
   REQUIRE(std::puts("SAME_PROGRAM_OK builds=3 failures=1 dispatches=0 readbacks=0") >= 0);
   REQUIRE(!std::fflush(stdout));
   return 0;
}
