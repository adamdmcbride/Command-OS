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
// Each output lane consumes a unique pair of read-only images. Rebind
// every descriptor between rounds, crossing the 32 and 64 slot boundaries.
constexpr unsigned R=128,W=64;
string source(){
    string text="__kernel void fan(";
    for(unsigned i=0;i<R;i++)text+="read_only image2d_t a"+to_string(i)+",";
    for(unsigned j=0;j<W;j++)text+=(j?",write_only image2d_t b":"write_only image2d_t b")+to_string(j);
    text+="){int2 p=(int2)(get_global_id(0),get_global_id(1));\n";
    for(unsigned j=0;j<W;j++){
        string k=to_string(j);
        text+="write_imageui(b"+k+",p,(read_imageui(a"+k+",p)*3u+read_imageui(a"+to_string(j+W)+",p)*5u+"+k+"u)&255u);\n";
    }
    return text+"}";
}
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
  cout<<"parameter bytes "<<number<size_t>(CL_DEVICE_MAX_PARAMETER_SIZE)<<" array layers "<<number<size_t>(CL_DEVICE_IMAGE_MAX_ARRAY_SIZE)<<" image buffer "<<number<size_t>(CL_DEVICE_IMAGE_MAX_BUFFER_SIZE)<<endl;
  require(query(CL_DEVICE_PROFILE)=="FULL_PROFILE","full profile");
  require(number<cl_uint>(CL_DEVICE_MAX_READ_IMAGE_ARGS)>=R && number<cl_uint>(CL_DEVICE_MAX_WRITE_IMAGE_ARGS)>=W,"slots");
  const string text=source();
  const char *code=text.c_str();
  auto prog=clCreateProgramWithSource(ctx,1,&code,nullptr,&rc);check(rc,"program");
  rc=clBuildProgram(prog,1,&dev,"-cl-std=CL3.1",nullptr,nullptr);
  if(rc){char log[16384]{};clGetProgramBuildInfo(prog,dev,CL_PROGRAM_BUILD_LOG,sizeof log,log,nullptr);cerr<<log<<endl;}
  check(rc,"build");
  auto k=clCreateKernel(prog,"fan",&rc);check(rc,"kernel");
  const cl_image_format format{CL_RGBA,CL_UNSIGNED_INT8};

  const size_t width=128,height=64,bytes=width*height*4;
  size_t origin[3]{},region[3]{width,height,1},local[2]{16,4};
  cl_image_desc desc{};desc.image_type=CL_MEM_OBJECT_IMAGE2D;desc.image_width=width;desc.image_height=height;
  auto value=[](unsigned id,size_t pos)->uint8_t{
      uint32_t x=uint32_t(pos)+id*0x9e3779b9u;x^=x>>16;x*=0x7feb352du;x^=x>>15;return x;
  };
  vector<unsigned char> data(bytes);
  vector<cl_mem> images(R+W);
  for(unsigned i=0;i<R+W;++i){
      for(size_t p=0;p<bytes;++p)data[p]=value(i,p);
      images[i]=clCreateImage(ctx,(i<R?CL_MEM_READ_ONLY:CL_MEM_WRITE_ONLY)|CL_MEM_COPY_HOST_PTR,&format,&desc,data.data(),&rc);
      check(rc,"image "+to_string(i));
  }
  for(unsigned r=0;r<4;++r){
      auto src=[&](unsigned i){return (i+33*r)%R;};
      auto dest=[&](unsigned j){return R+(j+17*r)%W;};
      for(unsigned i=0;i<R+W;++i){
          auto image=images[i<R?src(i):dest(i-R)];
          check(clSetKernelArg(k,i,sizeof image,&image),"slot "+to_string(i));
      }
      check(clEnqueueNDRangeKernel(q,k,2,nullptr,region,local,0,nullptr,nullptr),"enqueue");
      check(clFinish(q),"dispatch");
      for(unsigned j=0;j<W;++j){
          check(clEnqueueReadImage(q,images[dest(j)],CL_TRUE,origin,region,0,0,data.data(),0,nullptr,nullptr),"read");
          for(size_t p=0;p<bytes;p++){
              uint8_t want=3*value(src(j),p)+5*value(src(j+W),p)+j;
              if(data[p]!=want)throw runtime_error("mismatch round "+to_string(r)+" output "+to_string(j)+" byte "+to_string(p)+" expected "+to_string(want)+" got "+to_string(data[p]));
          }
      }
      cout<<"PASS round "<<r<<", "<<W*bytes<<" bytes"<<endl;
  }
  for(auto image:images)check(clReleaseMemObject(image),"release");
  check(clReleaseKernel(k),"kernel release");check(clReleaseProgram(prog),"program release");
  check(clReleaseCommandQueue(q),"queue release");check(clReleaseContext(ctx),"context release");
  cout<<"PASS 128 reads 64 writes 8388608 bytes verified"<<endl;
}catch(const exception&e){cerr<<e.what()<<endl;return 1;}
