// SPDX-License-Identifier: MIT
// Offline-only SDK initialization probe. Never part of the Pi payload.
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

constexpr char source[] = R"CLC(
kernel void tagged(global uint *out, uint stamp) {
    uint i = (uint)get_global_id(0);
    out[4 + i] = (stamp << 24) | (i << 8) | ((i * 37u + stamp) & 255u);
}
)CLC";


constexpr char functions[]=R"CLC(
kernel void mathcheck(global float *out, global float *in) {
   size_t i = get_global_id(0);
   out[i] = sin(in[i]) + erf(in[i]) + pow(fabs(in[i]), 0.75f);
}
)CLC";

int main(int argc,char**argv) {
   REQUIRE(argc==1 || (argc==2 && (!strcmp(argv[1],"copies") || !strcmp(argv[1],"globals") || !strcmp(argv[1],"mixed"))));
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
   puts("INIT_OK platform=rusticl shim=V3D-7.1.10.2 mappings=3");fflush(stdout);
   const auto tagged = [&]() -> int {
      const char *code=source;
      auto p=clCreateProgramWithSource(ctx,1,&code,nullptr,&err);
      REQUIRE(p && !err);
      REQUIRE(clBuildProgram(p,1,&d,"-cl-std=CL3.0",nullptr,nullptr)==CL_SUCCESS);
      cl_build_status status{};
      REQUIRE(!clGetProgramBuildInfo(p,d,CL_PROGRAM_BUILD_STATUS,sizeof(status),&status,nullptr));
      REQUIRE(status==CL_BUILD_SUCCESS);
      auto k=clCreateKernel(p,"tagged",&err);
      REQUIRE(k && !err);
      REQUIRE(!clReleaseKernel(k));
      REQUIRE(!clReleaseProgram(p));
      return 0;
   };
   REQUIRE(!tagged());
   puts("TAGGED_BEFORE_OK");fflush(stdout);
   if (argc==2 && !strcmp(argv[1],"copies")) {
      cl_uint data[72]{};
      const auto flags=CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR;
      auto b=clCreateBuffer(ctx,flags,sizeof(data),data,&err);
      REQUIRE(!b && err==CL_OUT_OF_RESOURCES);
      const cl_image_format fmt{CL_RGBA,CL_UNORM_INT8};
      cl_image_desc desc{};
      desc.image_type=CL_MEM_OBJECT_IMAGE2D;
      desc.image_width=8;
      desc.image_height=8;
      auto image=clCreateImage(ctx,flags|CL_MEM_ALLOC_HOST_PTR,&fmt,&desc,data,&err);
      REQUIRE(!image && err==CL_OUT_OF_RESOURCES);
      auto clean=clCreateBuffer(ctx,CL_MEM_READ_WRITE,sizeof(data),nullptr,&err);
      REQUIRE(clean && !err);
      REQUIRE(!clReleaseMemObject(clean));
      puts("COPY_REJECTED buffer=-5 staging_image=-5 ordinary=0");
   } else {
      const bool globals=argc==2 && !strcmp(argv[1],"globals");
      const bool mixed=argc==2 && !strcmp(argv[1],"mixed");
      const char *global_source=R"CLC(
global uint counter = 17u;
kernel void globalcheck(global uint *out) {
    *out = ++counter;
}
)CLC";
      const char *good="kernel void aaa(global uint *out) { *out = 7u; }\n";
      const char *codes[]={mixed?good:"",globals?global_source:functions};
      auto program=clCreateProgramWithSource(ctx,2,codes,nullptr,&err);
      REQUIRE(program && !err);
      const char *kernel=globals?"globalcheck":"mathcheck";
      for(unsigned round=0;round<2;++round) {
         const auto rc=clBuildProgram(program,1,&d,"-cl-std=CL3.0",nullptr,nullptr);
         cl_build_status status{};
         REQUIRE(!clGetProgramBuildInfo(program,d,CL_PROGRAM_BUILD_STATUS,sizeof(status),&status,nullptr));
         char log[4096]{};
         REQUIRE(!clGetProgramBuildInfo(program,d,CL_PROGRAM_BUILD_LOG,sizeof(log),log,nullptr));
         printf("BUILD_%u rc=%d status=%d log=%s\n",round,rc,status,log);fflush(stdout);
         REQUIRE(rc==CL_BUILD_PROGRAM_FAILURE && status==CL_BUILD_ERROR);
         REQUIRE(!strcmp(log,globals ? "Internal compilation error: program global initialization failed" :
            "Internal compilation error: constant buffer upload fence failed"));
         REQUIRE(!clCreateKernel(program,kernel,&err) && err==CL_INVALID_PROGRAM_EXECUTABLE);
         if(mixed) REQUIRE(!clCreateKernel(program,"aaa",&err) && err==CL_INVALID_PROGRAM_EXECUTABLE);
         cl_uint count=0;
         REQUIRE(clCreateKernelsInProgram(program,0,nullptr,&count)==CL_INVALID_PROGRAM_EXECUTABLE);
         REQUIRE(clGetProgramInfo(program,CL_PROGRAM_NUM_KERNELS,sizeof(count),&count,nullptr)==CL_INVALID_PROGRAM_EXECUTABLE);
      }
      REQUIRE(!clReleaseProgram(program));
   }
   REQUIRE(!tagged());
   REQUIRE(mapped());
   REQUIRE(!clReleaseContext(ctx));
   puts("HELPER_RECOVERY_OK tagged=2 dispatches=0 readbacks=0");
   REQUIRE(!fflush(stdout));
   return 0;
}
