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
// Exercise a real image at both axes of the advertised 16384 pixel limit.
// The second image has swapped orientation to cover layer pitch and coordinates.
const char*code=R"CLC(
__kernel void mirror(read_only image2d_t a,write_only image2d_t b,uint salt){
   int2 pos=(int2)(get_global_id(0),get_global_id(1));
   const sampler_t nearest=CLK_NORMALIZED_COORDS_FALSE|CLK_ADDRESS_CLAMP_TO_EDGE|CLK_FILTER_NEAREST;
   uint4 v=read_imageui(a,nearest,(int2)(get_image_width(a)-1-pos.x,pos.y));
   write_imageui(b,pos,(v.wzyx^salt)&255u);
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
  auto prog=clCreateProgramWithSource(ctx,1,&code,nullptr,&rc);check(rc,"program");
  rc=clBuildProgram(prog,1,&dev,"-cl-std=CL3.1",nullptr,nullptr);
  if(rc){char log[16384]{};clGetProgramBuildInfo(prog,dev,CL_PROGRAM_BUILD_LOG,sizeof log,log,nullptr);cerr<<log<<endl;}
  check(rc,"build");
  auto k=clCreateKernel(prog,"mirror",&rc);check(rc,"kernel");
  const cl_image_format format{CL_RGBA,CL_UNSIGNED_INT8};
  size_t total=0;
  for(size_t w:{16384,64}) {
    const size_t h=1048576/w;
    vector<unsigned char> a(4*w*h),out(a.size());
    for(size_t i=0;i<a.size();++i)a[i]=(i*17u+(i>>5u)*79u+(i>>11u)*23u+(i>>17u))&255u;
    cl_image_desc desc{};desc.image_type=CL_MEM_OBJECT_IMAGE2D;desc.image_width=w;desc.image_height=h;
    auto src=clCreateImage(ctx,CL_MEM_READ_ONLY|CL_MEM_COPY_HOST_PTR,&format,&desc,a.data(),&rc);check(rc,"upload");
    auto dst=clCreateImage(ctx,CL_MEM_WRITE_ONLY,&format,&desc,nullptr,&rc);check(rc,"dest");
    check(clSetKernelArg(k,0,sizeof src,&src),"input");
    check(clSetKernelArg(k,1,sizeof dst,&dst),"output");
    size_t global[]={w,h},origin[]={0,0,0},region[]={w,h,1},local[]={16,4};
    for(cl_uint r=0;r<8;r++){
      cl_uint salt=(31*r+17)&255;
      check(clSetKernelArg(k,2,sizeof salt,&salt),"salt");
      cl_event done{};
      check(clEnqueueNDRangeKernel(q,k,2,nullptr,global,local,0,nullptr,&done),"dispatch");
      check(clEnqueueReadImage(q,dst,CL_TRUE,origin,region,0,0,out.data(),1,&done,nullptr),"read");
      check(clReleaseEvent(done),"event");
      for(size_t y=0;y<h;y++)for(size_t x=0;x<w;x++)for(int c=0;c<4;c++)
        if(out[4*(y*w+x)+c]!=(a[4*(y*w+w-1-x)+3-c]^salt))
          throw runtime_error("mismatch x="+to_string(x)+" y="+to_string(y)+" channel="+to_string(c));
      total+=w*h;
    }
    check(clReleaseMemObject(src),"release source");check(clReleaseMemObject(dst),"release dest");
    cout<<"PASS "<<w<<"x"<<h<<" mirrored RGBA8UI image, 8 rounds"<<endl;
  }
  check(clReleaseKernel(k),"release kernel");check(clReleaseProgram(prog),"release program");
  check(clReleaseCommandQueue(q),"release queue");check(clReleaseContext(ctx),"release context");
  cout<<"PASS "<<total<<" pixels, zero differences"<<endl;
}catch(const exception&e){cerr<<e.what()<<endl;return 1;}
