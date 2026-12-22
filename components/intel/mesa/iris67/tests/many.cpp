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
  string text="__kernel void many(";
  for(int i=0;i<64;i++)text+=string(i?",":"")+"read_write image2d_t a"+to_string(i);
  text+="){int2 p=(int2)(get_global_id(0),get_global_id(1));";
  for(int i=0;i<64;i++){
    auto id=to_string(i);text+="write_imageui(a"+id+",p,read_imageui(a"+id+",p)^"+to_string(17+i)+"u);";
  }
  text+="}";const char *code=text.c_str();
  auto prog=clCreateProgramWithSource(ctx,1,&code,nullptr,&rc);check(rc,"program");
  rc=clBuildProgram(prog,1,&dev,"-cl-std=CL3.1",nullptr,nullptr);
  if(rc){char log[16384]{};clGetProgramBuildInfo(prog,dev,CL_PROGRAM_BUILD_LOG,sizeof log,log,nullptr);cerr<<log<<endl;}
  check(rc,"build");
  auto k=clCreateKernel(prog,"many",&rc);check(rc,"kernel");
  size_t shape[]={128,64,1},origin[]={0,0,0},local[]={16,4};
  vector<cl_mem> images(64);
  cl_image_desc d{};d.image_type=CL_MEM_OBJECT_IMAGE2D;d.image_width=shape[0];d.image_height=shape[1];
  vector<vector<uint32_t>> expected(64,vector<uint32_t>(128*64));
  vector<uint32_t> out(128*64);
  for(unsigned i=0;i<64;i++){
    auto &data=expected[i];for(unsigned j=0;j<data.size();j++)data[j]=(i+1)*0x8154be55u+j*0x4753259bu;
    cl_image_format fmt{cl_channel_order(i%2?CL_RGBA:CL_R),cl_channel_type(i%2?CL_UNSIGNED_INT8:CL_UNSIGNED_INT32)};
    images[i]=clCreateImage(ctx,CL_MEM_READ_WRITE|CL_MEM_COPY_HOST_PTR,&fmt,&d,data.data(),&rc);check(rc,"image");
  }
  for(unsigned round=0;round<6;++round){
    for(unsigned i=0;i<64;++i){
      unsigned id=(i+round*13)%64;
      check(clSetKernelArg(k,i,sizeof(cl_mem),&images[id]),"set");
      uint32_t mask=(i+17)*(id%2?0x01010101u:1u);
      for(auto &v:expected[id])v^=mask;
    }
    check(clEnqueueNDRangeKernel(q,k,2,nullptr,shape,local,0,nullptr,nullptr),"dispatch");
    for(unsigned i=0;i<64;i++){
      check(clEnqueueReadImage(q,images[i],CL_TRUE,origin,shape,0,0,out.data(),0,nullptr,nullptr),"read");
      if(out!=expected[i]){auto p=mismatch(out.begin(),out.end(),expected[i].begin()).first-out.begin();
        throw runtime_error("slot "+to_string(i)+" index "+to_string(p)+" expected "+to_string(expected[i][p])+" actual "+to_string(out[p]));}
    }
    cout<<"PASS read_write round "<<round<<endl;
  }
  for(auto m:images)check(clReleaseMemObject(m),"release");
  check(clReleaseKernel(k),"release");check(clReleaseProgram(prog),"release");check(clReleaseCommandQueue(q),"release");check(clReleaseContext(ctx),"release");
  cout<<"PASS 64 read_write bindings 3145728 words"<<endl;
}catch(const exception&e){cerr<<e.what()<<endl;return 1;}
