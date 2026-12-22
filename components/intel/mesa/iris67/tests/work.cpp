// Project 4 fx_dither against a scalar reference, plus exact integer tests.
// The OpenCL source is a shader payload, not a host-side fallback.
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
const char* code=R"CLC(
#pragma OPENCL FP_CONTRACT OFF
__kernel void probe(__global const uint* input,__global uint* output,uint salt){
  uint i=get_global_id(0);
#if defined(FX)
  float x=convert_float(i & 255u),y=convert_float((i>>8)&255u);
  float v=x*0.06711056f+y*0.00583715f;
  v=52.9829189f*(v-floor(v));
  output[i]=as_uint(v-floor(v));
#elif defined(LOCAL)
  __local uint shared[64];
  uint l=get_local_id(0);
  shared[l]=input[i]^salt;
  barrier(CLK_LOCAL_MEM_FENCE);
  output[i]=shared[l^33u];
#elif defined(SUB)
  uint lane=get_sub_group_local_id();
  uint data=lane+salt;
  uint width=get_sub_group_size();
  uint right=sub_group_shuffle(data,(lane+1)%width);
  uint prev=sub_group_rotate(data,1);
  uint down=sub_group_shuffle_down(data,1u);
  uint up=sub_group_shuffle_up(data,1u);
  output[i]=((right==salt+(lane+1)%width && prev==salt+(lane+1)%width && (lane+1==width || down==right) && (lane==0 || up==data-1u))?1u:0u);
#else
  output[i]=(input[i]^salt)*1664525u+1013904223u;
#endif
}
)CLC";
int main(int argc,char**argv)try{
  cout<<unitbuf;require(argc==3,"mode and standard");
  string mode=argv[1],standard=argv[2];
  require(mode=="FX"||mode=="LOCAL"||mode=="SUB"||mode=="INT"||mode=="IL","mode");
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
  cl_program prog;string options;
  if(mode=="IL"){
    ifstream in("kernel.spv",ios::binary);
    vector<char> data(istreambuf_iterator<char>(in),{});require(data.size()>16,"SPIR-V missing");
    prog=clCreateProgramWithIL(ctx,data.data(),data.size(),&rc);
  }else{
    prog=clCreateProgramWithSource(ctx,1,&code,nullptr,&rc);
    options="-cl-std=CL"+standard+" -D"+mode;
  }
  check(rc,"program");
  rc=clBuildProgram(prog,1,&dev,options.c_str(),nullptr,nullptr);
  if(rc){char msg[8192]{};clGetProgramBuildInfo(prog,dev,CL_PROGRAM_BUILD_LOG,sizeof msg,msg,nullptr);cerr<<msg<<endl;}
  check(rc,"build "+options);cout<<"compiled "<<mode<<" "<<options<<endl;
  auto k=clCreateKernel(prog,"probe",&rc);check(rc,"kernel");
  const size_t size=1048576, bytes=size*4, local=64;
  vector<uint32_t>a(size),b(size);
  for(unsigned i=0;i<size;i++)a[i]=0x924f3dcau*i+0x415e1201u;
  auto src=clCreateBuffer(ctx,CL_MEM_READ_ONLY|CL_MEM_COPY_HOST_PTR,bytes,a.data(),&rc);check(rc,"create input");
  auto dst=clCreateBuffer(ctx,CL_MEM_READ_WRITE,bytes,nullptr,&rc);check(rc,"create output");
  check(clSetKernelArg(k,0,sizeof(src),&src),"source");
  check(clSetKernelArg(k,1,sizeof(dst),&dst),"dest");
  const int rounds=12;unsigned mismatches=0;float peak=0;
  for(int r=0;r<rounds;r++){
    uint32_t salt=r*751u+321u;
    fill(b.begin(),b.end(),0xdeadbeefu);
    check(clEnqueueWriteBuffer(q,dst,CL_TRUE,0,bytes,b.data(),0,nullptr,nullptr),"initialize");
    check(clSetKernelArg(k,2,sizeof(salt),&salt),"salt");
    if(r==0){size_t proposed=0;
      check(clGetKernelSuggestedLocalWorkSize(q,k,1,nullptr,&size,&proposed),"3.1 local size");
      require(proposed>0&&proposed<=1024&&size%proposed==0,"invalid suggestion");
      cout<<"suggested "<<proposed<<endl;
    }
    check(clEnqueueNDRangeKernel(q,k,1,nullptr,&size,&local,0,nullptr,nullptr),"dispatch");
    check(clEnqueueReadBuffer(q,dst,CL_TRUE,0,bytes,b.data(),0,nullptr,nullptr),"read");
    for(unsigned i=0;i<size;i++){
      uint32_t want=(a[i]^salt)*1664525u+1013904223u;
      if(mode=="LOCAL")want=a[i^33u]^salt;
      if(mode=="SUB")want=1;
      if(mode=="IL")want=a[i]^salt;
      if(mode=="FX"){
        float v=(i&255u)*0.06711056f+((i>>8)&255u)*0.00583715f;
        v=52.9829189f*(v-floor(v));v-=floor(v);
        want=bit_cast<uint32_t>(v);peak=max(peak,abs(v-bit_cast<float>(b[i])));
      }
      if(want!=b[i]&&mismatches++<3)cerr<<"round "<<r<<" index "<<i<<" expected "<<want<<" got "<<b[i]<<endl;
    }
    require(!mismatches,"output mismatch count "+to_string(mismatches)+" peak "+to_string(peak));
  }
  check(clFinish(q),"finish");clReleaseMemObject(src);clReleaseMemObject(dst);clReleaseKernel(k);
  clReleaseProgram(prog);clReleaseCommandQueue(q);clReleaseContext(ctx);
  cout<<"PASS "<<mode<<" rounds "<<rounds<<" words "<<size*rounds<<" peak "<<peak<<endl;
  return 0;
}catch(exception&e){cerr<<"STOP "<<e.what()<<endl;return 1;}
