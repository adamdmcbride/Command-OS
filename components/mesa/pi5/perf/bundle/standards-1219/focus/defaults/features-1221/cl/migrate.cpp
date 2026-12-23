// SPDX-License-Identifier: MIT
// No-device test. The shim covers validation only. llvmpipe runs transfers.
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <CL/cl_ext.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <sys/stat.h>
#include <vector>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "REFUSE %d %s\n",__LINE__, #x); return 1; } } while (0)

int main(int argc, char **argv) {
   REQUIRE(argc==3 && argv[1][0]=='/' && (!strcmp(argv[2],"absent") || !strcmp(argv[2],"present")));
   const bool enabled=!strcmp(argv[2],"present");
   struct stat st{};
   REQUIRE(lstat("/dev/dri",&st)<0 && errno==ENOENT);
   cl_platform_id platform{};
   cl_uint n=0;
   REQUIRE(!clGetPlatformIDs(1,&platform,&n) && n==1);
   void *driver = dlopen(argv[1], RTLD_NOW | RTLD_NOLOAD);
   REQUIRE(driver);
   char name[512]{};
   REQUIRE(!clGetPlatformInfo(platform,CL_PLATFORM_NAME,sizeof(name),name,nullptr) && !strcmp(name,"rusticl"));
   cl_device_id d{};
   REQUIRE(!clGetDeviceIDs(platform,CL_DEVICE_TYPE_ALL,1,&d,&n) && n==1);
   REQUIRE(!clGetDeviceInfo(d,CL_DEVICE_NAME,sizeof(name),name,nullptr));
#ifdef V3D_SHIM
   REQUIRE(!strcmp(name,"V3D 7.1.10.2"));
#else
   REQUIRE(!strncmp(name,"llvmpipe",8));
#endif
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
      }
   }
   REQUIRE(hits==unsigned(enabled));
   auto fn=reinterpret_cast<clEnqueueMigrateMemObjectEXT_fn>(
       clGetExtensionFunctionAddressForPlatform(platform,"clEnqueueMigrateMemObjectEXT"));
   REQUIRE((fn!=nullptr)==enabled);
   if(!enabled) {
      REQUIRE(!clReleaseContext(ctx));
      REQUIRE(dlclose(driver)==0);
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

   REQUIRE(!clReleaseMemObject(buf));
#ifdef V3D_SHIM
   puts("SHIM_VALIDATION_OK invalid=10 dependencies=6 transfers=0");
#else
   // Each arm moves data through both directions with a nonzero sub-buffer
   // offset and a 2-D image whose 128-byte rows have 128 bytes of padding.
   for(bool core : {false,true}) {
      q=clCreateCommandQueueWithProperties(ctx,d,nullptr,&err);
      REQUIRE(q && !err);
      alignas(4096) std::array<unsigned char,12288> bytes;
      alignas(4096) std::array<unsigned char,256*7> pixels;
      bytes.fill(0x91);
      pixels.fill(0xa3);
      cl_mem parent=clCreateBuffer(ctx,CL_MEM_USE_HOST_PTR,bytes.size(),bytes.data(),&err);
      REQUIRE(parent && !err);
      cl_buffer_region slice{4096,4096};
      cl_mem sub=clCreateSubBuffer(parent,0,CL_BUFFER_CREATE_TYPE_REGION,&slice,&err);
      REQUIRE(sub && !err);
      cl_image_format fmt{CL_RGBA,CL_UNSIGNED_INT8};
      cl_image_desc desc{};
      desc.image_type=CL_MEM_OBJECT_IMAGE2D;
      desc.image_width=32;
      desc.image_height=7;
      desc.image_row_pitch=256;
      cl_mem image=clCreateImage(ctx,CL_MEM_USE_HOST_PTR,&fmt,&desc,pixels.data(),&err);
      REQUIRE(image && !err);
      std::array<unsigned char,4096> payload{};
      std::array<unsigned char,128*7> texels{};
      for(size_t j=0;j<payload.size();++j) payload[j]=static_cast<unsigned char>(j*37+core+1);
      for(size_t j=0;j<texels.size();++j) texels[j]=static_cast<unsigned char>(j*19+core+3);
      const size_t origin[]={0,0,0}, extent[]={32,7,1};
      REQUIRE(!clEnqueueWriteBuffer(q,sub,CL_TRUE,0,payload.size(),payload.data(),0,nullptr,nullptr));
      REQUIRE(!clEnqueueWriteImage(q,image,CL_TRUE,origin,extent,128,0,texels.data(),0,nullptr,nullptr));
      const cl_mem objects[]={sub,image};
      cl_event gate=clCreateUserEvent(ctx,&err);
      REQUIRE(gate && !err);
      cl_event events[2]{};
      for(unsigned i=0;i<2;++i) {
         const cl_event dep=i ? events[0] : gate;
         cl_int rc=core ? clEnqueueMigrateMemObjects(q,2,objects,i,1,&dep,&events[i])
                        : fn(q,2,objects,i,1,&dep,&events[i]);
         REQUIRE(!rc && events[i]);
         cl_command_type type{};
         REQUIRE(!clGetEventInfo(events[i],CL_EVENT_COMMAND_TYPE,sizeof type,&type,nullptr));
         REQUIRE(type==cl_command_type(core?CL_COMMAND_MIGRATE_MEM_OBJECTS:CL_COMMAND_MIGRATE_MEM_OBJECT_EXT));
      }
      // Neither the user gate nor the two migrations may be bypassed.
      cl_int state=0;
      REQUIRE(!clGetEventInfo(events[1],CL_EVENT_COMMAND_EXECUTION_STATUS,sizeof state,&state,nullptr));
      REQUIRE(state>0);
      REQUIRE(!clReleaseMemObject(sub));
      REQUIRE(!clSetUserEventStatus(gate,CL_COMPLETE));
      REQUIRE(!clFlush(q));
      REQUIRE(!clWaitForEvents(2,events));
      // Check the actual host update before any API read could populate it.
      for(size_t i=0;i<bytes.size();++i)
         REQUIRE(bytes[i]==((i>=4096 && i<8192)?payload[i-4096]:0x91));
      for(size_t i=0;i<pixels.size();++i)
         REQUIRE(pixels[i]==((i%256<128)?texels[(i/256)*128+i%256]:0xa3));
      std::array<unsigned char,12288> readback{};
      std::array<unsigned char,128*7> result{};
      REQUIRE(!clEnqueueReadBuffer(q,parent,CL_TRUE,0,readback.size(),readback.data(),0,nullptr,nullptr));
      REQUIRE(!clEnqueueReadImage(q,image,CL_TRUE,origin,extent,128,0,result.data(),0,nullptr,nullptr));
      REQUIRE(readback==bytes && result==texels);
      REQUIRE(!clReleaseEvent(gate));
      for(auto e:events) REQUIRE(!clReleaseEvent(e));
      REQUIRE(!clFinish(q));
      REQUIRE(!clReleaseMemObject(image) && !clReleaseMemObject(parent));
      REQUIRE(!clReleaseCommandQueue(q));
   }
   puts("MIGRATE_OK invalid=10 dependencies=6 core=2 ext=2 host_bytes=28160 readback_bytes=26368");
#endif
   REQUIRE(!clReleaseContext(ctx));
   REQUIRE(dlclose(driver)==0);
}
