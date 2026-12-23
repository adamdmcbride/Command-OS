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

#include <CL/cl_ext.h>
#include <vector>
#include <algorithm>

int main(int argc,char**argv) {
   REQUIRE(argc==2 && (!strcmp(argv[1],"old") || !strcmp(argv[1],"new")));
   const bool enabled=!strcmp(argv[1],"new");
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
   size_t len=0;
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_EXTENSIONS,0,nullptr,&len) && len && len<65536);
   std::vector<char> raw(len);
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_EXTENSIONS,len,raw.data(),nullptr) && !raw.back());
   std::string list=std::string(" ")+raw.data()+" ";
   REQUIRE((list.find(" cl_ext_migrate_memobject ")!=std::string::npos)==enabled);
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_EXTENSIONS_WITH_VERSION,0,nullptr,&len) &&
           len && len<65536 && len%sizeof(cl_name_version)==0);
   std::vector<cl_name_version> versions(len/sizeof(cl_name_version));
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_EXTENSIONS_WITH_VERSION,len,versions.data(),nullptr));
   unsigned hits=0;
   for(const auto &v:versions) {
      if(!strcmp(v.name,"cl_ext_migrate_memobject")) {
         REQUIRE(v.version==CL_MAKE_VERSION(1,0,0));
         ++hits;
      } else printf("EXT %s %u\n",v.name,v.version);
   }
   REQUIRE(hits==unsigned(enabled));
   auto fn=reinterpret_cast<clEnqueueMigrateMemObjectEXT_fn>(
       clGetExtensionFunctionAddressForPlatform(platform,"clEnqueueMigrateMemObjectEXT"));
   REQUIRE((fn!=nullptr)==enabled);
   if(!enabled) {
      REQUIRE(!clReleaseContext(ctx));
      puts("BASELINE_OK");
      return 0;
   }

   auto q=clCreateCommandQueueWithProperties(ctx,d,nullptr,&err);
   REQUIRE(q && !err);
   auto second=clCreateContext(nullptr,1,&d,nullptr,nullptr,&err);
   REQUIRE(second && !err);
   cl_mem buf=clCreateBuffer(ctx,CL_MEM_READ_WRITE,256,nullptr,&err);
   REQUIRE(buf && !err);
   cl_mem other=clCreateBuffer(second,CL_MEM_READ_WRITE,256,nullptr,&err);
   REQUIRE(other && !err);
   cl_event foreign=clCreateUserEvent(second,&err);
   REQUIRE(foreign && !err);
   cl_mem invalid[]={buf,nullptr};
   cl_event out=nullptr;
   REQUIRE(fn(q,0,&buf,0,0,nullptr,&out)==CL_INVALID_VALUE);
   REQUIRE(fn(q,1,nullptr,0,0,nullptr,&out)==CL_INVALID_VALUE);
   REQUIRE(fn(q,2,invalid,0,0,nullptr,&out)==CL_INVALID_MEM_OBJECT);
   REQUIRE(fn(q,1,&other,0,0,nullptr,&out)==CL_INVALID_CONTEXT);
   REQUIRE(fn(q,1,&buf,0,1,&foreign,&out)==CL_INVALID_CONTEXT);
   REQUIRE(fn(q,1,&buf,0,1,nullptr,&out)==CL_INVALID_EVENT_WAIT_LIST);
   REQUIRE(fn(q,1,&buf,0,0,&foreign,&out)==CL_INVALID_EVENT_WAIT_LIST);
   for(auto flags:{2ull,3ull,1ull<<63})
      REQUIRE(fn(q,1,&buf,flags,0,nullptr,&out)==CL_INVALID_VALUE);
   REQUIRE(!out);
   REQUIRE(!clSetUserEventStatus(foreign,CL_COMPLETE));
   REQUIRE(!clReleaseEvent(foreign) && !clReleaseMemObject(other));
   REQUIRE(!clReleaseContext(second) && !clReleaseCommandQueue(q));
   // A failed prerequisite must never turn into a successful migration.
   for(bool early:{false,true}) for(unsigned mode:{0u,1u,2u}) {
      q=clCreateCommandQueueWithProperties(ctx,d,nullptr,&err);
      REQUIRE(q && !err);
      auto dep=clCreateUserEvent(ctx,&err);
      REQUIRE(!err && dep);
      if(early) REQUIRE(!clSetUserEventStatus(dep,-81));
      out=nullptr;
      cl_mem objects[]={buf,buf};
      if(mode<2) REQUIRE(!fn(q,2,objects,mode,1,&dep,&out));
      else REQUIRE(!clEnqueueMigrateMemObjects(q,2,objects,CL_MIGRATE_MEM_OBJECT_CONTENT_UNDEFINED,1,&dep,&out));
      REQUIRE(out);
      if(!early) REQUIRE(!clSetUserEventStatus(dep,-81));
      REQUIRE(!clFlush(q));
      REQUIRE(clWaitForEvents(1,&out)==CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST);
      cl_command_type type=0;
      REQUIRE(!clGetEventInfo(out,CL_EVENT_COMMAND_TYPE,sizeof(type),&type,nullptr));
      REQUIRE(type==cl_command_type(mode<2 ? CL_COMMAND_MIGRATE_MEM_OBJECT_EXT : CL_COMMAND_MIGRATE_MEM_OBJECTS));
      cl_int status=0;
      REQUIRE(!clGetEventInfo(out,CL_EVENT_COMMAND_EXECUTION_STATUS,sizeof(status),&status,nullptr));
      REQUIRE(status==-81);
      REQUIRE(!clReleaseEvent(dep) && !clReleaseEvent(out) && !clReleaseCommandQueue(q));
   }
   REQUIRE(!clReleaseMemObject(buf) && mapped() && !clReleaseContext(ctx));
   puts("MIGRATE_OK invalid=10 dependencies=6 ext=4 core=2 dispatches=0");
}
