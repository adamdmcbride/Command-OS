// SPDX-License-Identifier: MIT
#define CL_TARGET_OPENCL_VERSION 310
#include <CL/cl.h>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>
#include <cerrno>
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"REFUSED %d %s\n",__LINE__,#x);return 2;} } while(false)
int main(){
    CHECK(access("/dev/dri",F_OK)==-1 && errno==ENOENT);
    cl_uint n{}; cl_platform_id p{}; cl_device_id d{};
    CHECK(clGetPlatformIDs(1,&p,&n)==CL_SUCCESS && n==1);
    CHECK(clGetDeviceIDs(p,CL_DEVICE_TYPE_GPU,1,&d,&n)==CL_SUCCESS && n==1);
    char name[256]{};
    CHECK(!clGetDeviceInfo(d, CL_DEVICE_NAME,sizeof name,name,nullptr) && !std::strcmp(name,"V3D 7.1.10.2"));
    cl_int err{};
    auto c=clCreateContext(nullptr,1,&d,nullptr,nullptr,&err);CHECK(!err&&c);
    auto q=clCreateCommandQueueWithProperties(c,d,nullptr,&err);CHECK(!err&&q);
    const char *src="__kernel void point(__global int *dst){dst[get_global_id(0)]=11;}";
    auto prog=clCreateProgramWithSource(c,1,&src,nullptr,&err);CHECK(!err&&prog);
    err=clBuildProgram(prog,1,&d,nullptr,nullptr,nullptr);
    if(err){char log[2048]{};clGetProgramBuildInfo(prog,d,CL_PROGRAM_BUILD_LOG,sizeof log,log,nullptr);std::fprintf(stderr,"build %d %.512s\n",err,log);}
    CHECK(!err);
    auto k=clCreateKernel(prog,"point",&err);CHECK(!err&&k);
    cl_mem b=clCreateBuffer(c,CL_MEM_WRITE_ONLY,1<<18,nullptr,&err);CHECK(!err&&b);
    CHECK(clSetKernelArg(k,0,sizeof b,&b)==CL_SUCCESS);
    using F=decltype(&clGetKernelSuggestedLocalWorkSize);
    auto f=reinterpret_cast<F>(dlsym(RTLD_DEFAULT,"clGetKernelSuggestedLocalWorkSize"));
    auto ext=reinterpret_cast<F>(clGetExtensionFunctionAddressForPlatform(p,"clGetKernelSuggestedLocalWorkSizeKHR"));
    CHECK(f && ext);
    size_t bound{};CHECK(!clGetKernelWorkGroupInfo(k,d,CL_KERNEL_WORK_GROUP_SIZE,sizeof bound,&bound,nullptr));
    size_t g[]={128,16,8},off[]={1,3,7};
    for(unsigned i=1;i<=3;++i){
        size_t core[4]={0,0,0,11},alias[4]={0,0,0,11};
        CHECK(!f(q,k,i,off,g,core)&&!ext(q,k,i,off,g,alias));
        size_t product=1;
        for(unsigned j=0;j<i;++j){
            CHECK(core[j] && core[j]<=g[j] && bound/product>=core[j]);
            product*=core[j];
        }
        CHECK(core[3]==11 && !std::memcmp(core,alias,sizeof core));
        std::printf("SUGGEST dims=%u result=%zu,%zu,%zu\n",i,core[0],core[1],core[2]);
    }
    size_t out[4]{};
    CHECK(f(q,k,4,off,g,out)==CL_INVALID_WORK_DIMENSION);
    CHECK(f(q,k,1,off,g,nullptr)==CL_INVALID_VALUE);
    CHECK(!clReleaseMemObject(b)&&!clReleaseKernel(k)&&!clReleaseProgram(prog));
    CHECK(!clReleaseCommandQueue(q)&&!clReleaseContext(c));
    puts("LOCAL_SIZE_PASS core=3 alias=3 rejections=2 submissions=0");
}
