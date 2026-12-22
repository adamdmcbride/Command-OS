#define CL_TARGET_OPENCL_VERSION 310
#include <CL/cl.h>
#include <cmath>
#include <vector>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <algorithm>
#include <cstdint>
#include <bit>
using namespace std;
void require(bool ok,string why){if(!ok)throw runtime_error(why);}
void check(cl_int n,string what){require(n==CL_SUCCESS,what+" returned "+to_string(n));}
cl_device_id dev;
string query(cl_device_info key){
    size_t len=0;check(clGetDeviceInfo(dev,key,0,nullptr,&len),"size");
    string s(len,'\0');check(clGetDeviceInfo(dev,key,len,s.data(),nullptr),"string");
    return s.c_str();
}
template<class T>T number(cl_device_info key){T x;check(clGetDeviceInfo(dev,key,sizeof x,&x,nullptr),"value");return x;}
int main()try{
  cout<<unitbuf;
  cl_uint n=0;cl_platform_id platform{};
  check(clGetPlatformIDs(1,&platform,&n),"platform");require(n==1,"platform count");
  check(clGetDeviceIDs(platform,CL_DEVICE_TYPE_GPU,1,&dev,&n),"GPU");require(n==1,"GPU count");
  auto name=query(CL_DEVICE_NAME);
  cout<<name<<" | "<<query(CL_DEVICE_VERSION)<<" | "<<query(CL_DEVICE_PROFILE)<<" | "<<query(CL_DRIVER_VERSION)<<endl;
  require(name.find("5100")!=name.npos&&name.find("zink")!=name.npos&&number<cl_uint>(CL_DEVICE_VENDOR_ID)==0x8086,"unexpected GPU");
  auto ver=number<cl_version>(CL_DEVICE_NUMERIC_VERSION);
  require(ver>=CL_MAKE_VERSION(3,1,0),"needs 3.1");
  cout<<"device "<<CL_VERSION_MAJOR(ver)<<"."<<CL_VERSION_MINOR(ver)<<" address "<<number<cl_uint>(CL_DEVICE_ADDRESS_BITS)<<" | "<<query(CL_DEVICE_IL_VERSION)<<endl;
  if(ver>=CL_MAKE_VERSION(3,1,0)){
    for(auto attr:{CL_DEVICE_SPIRV_CAPABILITIES,CL_DEVICE_UUID,CL_DRIVER_UUID}){
      size_t count=0;check(clGetDeviceInfo(dev,attr,0,nullptr,&count),"3.1 query");
      vector<unsigned char> bytes(count);check(clGetDeviceInfo(dev,attr,count,bytes.data(),nullptr),"3.1 read");
      require(count>0 && any_of(bytes.begin(),bytes.end(),[](auto b){return b!=0;}),"3.1 empty");
      cout<<"property "<<attr<<" size "<<count<<endl;
    }
  }
  cl_int rc=0;cl_context ctx=clCreateContext(nullptr,1,&dev,nullptr,nullptr,&rc);check(rc,"context");
  cl_command_queue q=clCreateCommandQueueWithProperties(ctx,dev,nullptr,&rc);check(rc,"queue");

  require(number<cl_bool>(CL_DEVICE_IMAGE_SUPPORT),"images");
  cout<<"dimensions "<<number<size_t>(CL_DEVICE_IMAGE2D_MAX_WIDTH)<<" x "<<number<size_t>(CL_DEVICE_IMAGE2D_MAX_HEIGHT)
      <<" read "<<number<cl_uint>(CL_DEVICE_MAX_READ_IMAGE_ARGS)<<" write "<<number<cl_uint>(CL_DEVICE_MAX_WRITE_IMAGE_ARGS)
      <<" samplers "<<number<cl_uint>(CL_DEVICE_MAX_SAMPLERS)<<endl;
  require(number<size_t>(CL_DEVICE_IMAGE2D_MAX_WIDTH)>=16384 && number<size_t>(CL_DEVICE_IMAGE2D_MAX_HEIGHT)>=16384,"image dimensions");
  require(query(CL_DEVICE_PROFILE)=="FULL_PROFILE","profile");
  unsigned max_count=number<cl_uint>(CL_DEVICE_MAX_SAMPLERS);
  require(max_count>=16,"sampler limit");
  for(unsigned count:{16u,32u}){
    if(count>max_count)continue;
    string src="__kernel void sample_test(read_only image2d_t a,__global uint *dst";
    for(unsigned i=0;i<count;i++)src+=",sampler_t s"+to_string(i);
    src+="){int x=get_global_id(0); float2 p=(float2)((float)((x%64)-24)+0.5f,0.5f)/(float2)(16.0f,1.0f);";
    for(unsigned i=0;i<count;i++){
      auto n=to_string(i);src+="dst[x*"+to_string(count)+"+"+n+"]=read_imageui(a,s"+n+",p).x;";
    }
    src+="}";
    auto code=src.c_str();
    auto prog=clCreateProgramWithSource(ctx,1,&code,nullptr,&rc);check(rc,"program");
    rc=clBuildProgram(prog,1,&dev,"-cl-std=CL3.1",nullptr,nullptr);
    if(rc){char log[16384]{};clGetProgramBuildInfo(prog,dev,CL_PROGRAM_BUILD_LOG,sizeof log,log,nullptr);cerr<<log<<endl;}
    check(rc,"build");auto k=clCreateKernel(prog,"sample_test",&rc);check(rc,"kernel");
    cl_image_desc d{};d.image_type=CL_MEM_OBJECT_IMAGE2D;d.image_width=16;d.image_height=1;
    cl_image_format f{CL_RGBA,CL_UNSIGNED_INT8};
    uint8_t pixels[16*4]{};
    for(unsigned i=0;i<16;++i)pixels[i*4]=i+11;
    auto im=clCreateImage(ctx,CL_MEM_READ_ONLY|CL_MEM_COPY_HOST_PTR,&f,&d,pixels,&rc);check(rc,"image");
    size_t global=65536,local=64;
    vector<uint32_t> out(global*count);
    auto buf=clCreateBuffer(ctx,CL_MEM_WRITE_ONLY,out.size()*4,nullptr,&rc);check(rc,"buffer");
    check(clSetKernelArg(k,0,sizeof im,&im),"image arg");check(clSetKernelArg(k,1,sizeof buf,&buf),"buffer arg");
    const cl_sampler_properties modes[]={CL_ADDRESS_CLAMP_TO_EDGE,CL_ADDRESS_REPEAT,CL_ADDRESS_MIRRORED_REPEAT,CL_ADDRESS_CLAMP};
    vector<cl_sampler> samplers(count);
    for(unsigned i=0;i<count;++i){
      cl_sampler_properties props[]={CL_SAMPLER_NORMALIZED_COORDS,CL_TRUE,CL_SAMPLER_ADDRESSING_MODE,modes[i%4],CL_SAMPLER_FILTER_MODE,CL_FILTER_NEAREST,0};
      samplers[i]=clCreateSamplerWithProperties(ctx,props,&rc);check(rc,"sampler");
    }
    for(unsigned round=0;round<6;++round){
      auto pick=[&](unsigned i){return (i ^ ((i>>4)&1) ^ (round%4))%count;};
      for(unsigned i=0;i<count;++i)check(clSetKernelArg(k,2+i,sizeof(cl_sampler),&samplers[pick(i)]),"bind");
      check(clEnqueueNDRangeKernel(q,k,1,nullptr,&global,&local,0,nullptr,nullptr),"enqueue");
      check(clEnqueueReadBuffer(q,buf,CL_TRUE,0,out.size()*4,out.data(),0,nullptr,nullptr),"read");
      for(unsigned x=0;x<global;x++)for(unsigned j=0;j<count;j++){
        int a=int(x%64)-24,fold=(a+32)%32;
        unsigned expected=0;
        switch(pick(j)%4){
          case 0:expected=11+clamp(a,0,15);break;
          case 1:expected=11+fold%16;break;
          case 2:expected=11+min(fold,31-fold);break;
          case 3:expected=a>=0&&a<16?11+a:0;break;
        }
        if(out[x*count+j]!=expected)throw runtime_error("sampler "+to_string(j)+" x "+to_string(a)+" got "+to_string(out[x*count+j])+" expected "+to_string(expected));
      }
    }
    for(auto item:samplers)check(clReleaseSampler(item),"release sampler");
    check(clReleaseMemObject(im),"release image");check(clReleaseMemObject(buf),"release buffer");
    check(clReleaseKernel(k),"release kernel");check(clReleaseProgram(prog),"release program");
    cout<<"PASS "<<count<<" sampler bindings, "<<out.size()*6<<" samples"<<endl;
  }
  check(clReleaseCommandQueue(q),"release queue");check(clReleaseContext(ctx),"release context");
  cout<<"PASS required sampler bindings"<<endl;
}catch(const exception&e){cerr<<e.what()<<endl;return 1;}
