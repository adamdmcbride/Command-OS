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
#include <cstring>
const char*code=R"CLC(
__kernel void revf(read_write image2d_t a) {
   int2 p=(int2)(get_global_id(0),get_global_id(1));
   float4 v=read_imagef(a,p);
   write_imagef(a,p,1.0f-v);
}
__kernel void revi(read_write image2d_t a) {
   int2 p=(int2)(get_global_id(0),get_global_id(1));
   int4 v=read_imagei(a,p);
   write_imagei(a,p,v^90);
}
__kernel void revu(read_write image2d_t a) {
   int2 p=(int2)(get_global_id(0),get_global_id(1));
   uint4 v=read_imageui(a,p);
   write_imageui(a,p,v^90u);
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

  require(number<cl_bool>(CL_DEVICE_IMAGE_SUPPORT),"images");
  cout<<"dimensions "<<number<size_t>(CL_DEVICE_IMAGE2D_MAX_WIDTH)<<" x "<<number<size_t>(CL_DEVICE_IMAGE2D_MAX_HEIGHT)
      <<" read "<<number<cl_uint>(CL_DEVICE_MAX_READ_IMAGE_ARGS)<<" write "<<number<cl_uint>(CL_DEVICE_MAX_WRITE_IMAGE_ARGS)
      <<" samplers "<<number<cl_uint>(CL_DEVICE_MAX_SAMPLERS)<<endl;
  require(number<size_t>(CL_DEVICE_IMAGE2D_MAX_WIDTH)>=16384 && number<size_t>(CL_DEVICE_IMAGE2D_MAX_HEIGHT)>=16384,"image dimensions");
  auto rw=number<cl_uint>(CL_DEVICE_MAX_READ_WRITE_IMAGE_ARGS);
  cout<<"read_write slots "<<rw<<endl;require(rw>=64,"read_write missing");
  require(query(CL_DEVICE_PROFILE)=="FULL_PROFILE","profile");
  auto prog=clCreateProgramWithSource(ctx,1,&code,nullptr,&rc);check(rc,"program");
  rc=clBuildProgram(prog,1,&dev,"-cl-std=CL3.1",nullptr,nullptr);
  if(rc){char log[16384]{};clGetProgramBuildInfo(prog,dev,CL_PROGRAM_BUILD_LOG,sizeof log,log,nullptr);cerr<<log<<endl;}
  check(rc,"build");
  auto kf=clCreateKernel(prog,"revf",&rc);check(rc,"revf");
  auto ki=clCreateKernel(prog,"revi",&rc);check(rc,"revi");
  auto ku=clCreateKernel(prog,"revu",&rc);check(rc,"revu");
  struct F{cl_channel_type type;unsigned bytes;cl_kernel k;};
  vector<F> formats={{CL_UNSIGNED_INT32,4,ku},{CL_UNSIGNED_INT16,2,ku},{CL_UNSIGNED_INT8,1,ku},
      {CL_SIGNED_INT8,1,ki},{CL_SIGNED_INT16,2,ki},{CL_SIGNED_INT32,4,ki},
      {CL_UNORM_INT8,1,kf},{CL_HALF_FLOAT,2,kf},{CL_FLOAT,4,kf}};
  size_t dims[]={256,128,1},local[]={16,4},origin[]={0,0,0};int bad=0;
  for(auto f:formats)for(unsigned ch:{1u,4u}){
      const cl_image_format fmt{cl_channel_order(ch==4?CL_RGBA:CL_R),f.type};
      cl_image_desc d{};d.image_type=CL_MEM_OBJECT_IMAGE2D;d.image_width=dims[0];d.image_height=dims[1];
      size_t count=dims[0]*dims[1]*ch;
      vector<uint8_t> input(count*f.bytes),expected(input.size()),out(input.size());
      for(unsigned i=0;i<count;++i){
          uint32_t v=i*0x91c62323u+5u;uint32_t target=v^90;
          if(f.type==CL_UNORM_INT8)target=255u-(v&255u);
          if(f.type==CL_HALF_FLOAT){v=(i%2)?0x3400:0x3a00;target=(i%2)?0x3a00:0x3400;}
          if(f.type==CL_FLOAT){v=bit_cast<uint32_t>(float(i%16)/16);target=bit_cast<uint32_t>(1-float(i%16)/16);}
          memcpy(&input[i*f.bytes],&v,f.bytes);memcpy(&expected[i*f.bytes],&target,f.bytes);
      }
      auto im=clCreateImage(ctx,CL_MEM_READ_WRITE|CL_MEM_COPY_HOST_PTR,&fmt,&d,input.data(),&rc);check(rc,"image");
      check(clSetKernelArg(f.k,0,sizeof im,&im),"arg");
      cout<<"test "<<f.type<<" x "<<ch<<" ";
      for(unsigned round=0;round<3;++round)check(clEnqueueNDRangeKernel(q,f.k,2,nullptr,dims,local,0,nullptr,nullptr),"dispatch");
      check(clEnqueueReadImage(q,im,CL_TRUE,origin,dims,0,0,out.data(),0,nullptr,nullptr),"readback");
      check(clReleaseMemObject(im),"release");
      if(out!=expected){auto p=mismatch(out.begin(),out.end(),expected.begin()).first-out.begin();cout<<"FAIL byte "<<p<<" got "<<unsigned(out[p])<<" expected "<<unsigned(expected[p])<<endl;++bad;}
      else cout<<"OK"<<endl;
  }
  for(auto k:{ku,ki,kf})check(clReleaseKernel(k),"release");
  check(clReleaseProgram(prog),"release");check(clReleaseCommandQueue(q),"release");check(clReleaseContext(ctx),"release");
  require(bad==0,"read_write failures "+to_string(bad));cout<<"PASS 18 typed read_write images"<<endl;
}catch(const exception&e){cerr<<e.what()<<endl;return 1;}
