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
// Exact dyadic inputs, a low-order bit that float cannot represent, and fused operations.
const char*code=R"CLC(
#pragma OPENCL EXTENSION cl_khr_fp64 : enable
#pragma OPENCL FP_CONTRACT OFF
__kernel void numeric(__global const double *input,__global double4 *output,double scale){
   uint i=get_global_id(0);
   double x=input[i];
   double a=x+scale;
   double z=1.0+0x1.0p-35;
   double f=fma(x,z,-x);
   double r=(x-0x1.0p+33)*0.125;
   double n=rint(r);
   output[i]=(double4)(a,f,r,n);
}
)CLC";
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


  auto cfg=number<cl_device_fp_config>(CL_DEVICE_DOUBLE_FP_CONFIG);
  cout<<"double flags "<<cfg<<endl;
  require(cfg!=0&&query(CL_DEVICE_EXTENSIONS).find("cl_khr_fp64")!=string::npos,"missing FP64");
  auto prog=clCreateProgramWithSource(ctx,1,&code,nullptr,&rc);check(rc,"program");
  rc=clBuildProgram(prog,1,&dev,"-cl-std=CL3.1",nullptr,nullptr);
  if(rc){char log[8192]{};clGetProgramBuildInfo(prog,dev,CL_PROGRAM_BUILD_LOG,sizeof log,log,nullptr);cerr<<log<<endl;}
  check(rc,"build");
  auto k=clCreateKernel(prog,"numeric",&rc);check(rc,"kernel");
  const size_t elements=262144,group=64;
  vector<double> a(elements),out(4*elements);
  for(size_t i=0;i<elements;i++)a[i]=0x1p33+double(int(i)-131072)*0.0625+double(i%11)*0x1p-17;
  auto src=clCreateBuffer(ctx,CL_MEM_READ_ONLY|CL_MEM_COPY_HOST_PTR,elements*8,a.data(),&rc);check(rc,"upload");
  auto dst=clCreateBuffer(ctx,CL_MEM_WRITE_ONLY,elements*32,nullptr,&rc);check(rc,"allocate");
  check(clSetKernelArg(k,0,sizeof src,&src),"input");
  check(clSetKernelArg(k,1,sizeof dst,&dst),"output");
  size_t bad[4]={};
  for(size_t r=0;r<12;r++){
      double scale=(r+1)*0x1p-18;
      check(clSetKernelArg(k,2,sizeof scale,&scale),"scale");
      check(clEnqueueNDRangeKernel(q,k,1,nullptr,&elements,&group,0,nullptr,nullptr),"dispatch");
      check(clEnqueueReadBuffer(q,dst,CL_TRUE,0,elements*32,out.data(),0,nullptr,nullptr),"read");
      for(size_t i=0;i<elements;i++){
        double v=(a[i]-0x1p33)*0.125;
        const double ref[]={a[i]+scale,a[i]*0x1p-35,v,nearbyint(v)};
        for(int j=0;j<4;j++)if(out[i*4+j]!=ref[j]) {
          if(!bad[j])cout<<"mismatch "<<i<<" lane "<<j<<" expected "<<hexfloat<<ref[j]<<" saw "<<out[i*4+j]<<endl;
          ++bad[j];
        }
      }
  }
  check(clReleaseMemObject(src),"release src");check(clReleaseMemObject(dst),"release dst");
  check(clReleaseKernel(k),"release kernel");check(clReleaseProgram(prog),"release program");
  check(clReleaseCommandQueue(q),"release queue");check(clReleaseContext(ctx),"release context");
  cout<<"errors "<<bad[0]<<" "<<bad[1]<<" "<<bad[2]<<" "<<bad[3]<<endl;
  require(!bad[0]&&!bad[1]&&!bad[2]&&!bad[3],"unexpected FP64 result");
  cout<<"PASS FP64 "<<elements*12*4<<" values"<<endl;
}catch(const exception&e){cerr<<e.what()<<endl;return 1;}
