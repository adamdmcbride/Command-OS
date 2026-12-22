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
const char *code=R"CLC(
__kernel void copyf(read_only image2d_t a,write_only image2d_t b) {
  int2 p=(int2)(get_global_id(0),get_global_id(1));
  write_imagef(b,p,read_imagef(a,p).wzyx);
}
__kernel void copyi(read_only image2d_t a,write_only image2d_t b) {
  int2 p=(int2)(get_global_id(0),get_global_id(1));
  write_imagei(b,p,read_imagei(a,p).wzyx);
}
__kernel void copyu(read_only image2d_t a,write_only image2d_t b) {
  int2 p=(int2)(get_global_id(0),get_global_id(1));
  write_imageui(b,p,read_imageui(a,p).wzyx);
}
__kernel void layers(read_only image2d_array_t a,write_only image2d_array_t b) {
  int4 p=(int4)(get_global_id(0),get_global_id(1),get_global_id(2),0);
  int4 q=p;q.z=2047-p.z;
  write_imageui(b,p,read_imageui(a,q)^123u);
}
__kernel void bgra(read_only image1d_buffer_t a,write_only image1d_buffer_t b) {
  int p=get_global_id(0);
  write_imagef(b,p,read_imagef(a,65535-p).wzyx);
}
__kernel void buffer_copy(read_only image1d_buffer_t a,write_only image1d_buffer_t b) {
  int p=get_global_id(0);
  write_imageui(b,p,read_imageui(a,65535-p)^123u);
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
  require(query(CL_DEVICE_PROFILE)=="FULL_PROFILE","profile");
  struct Format{cl_channel_order order;cl_channel_type type;unsigned bytes;const char* kernel;};
  vector<Format> required{
    {CL_RGBA,CL_UNORM_INT8,1,"copyf"},{CL_RGBA,CL_UNORM_INT16,2,"copyf"},
    {CL_RGBA,CL_SIGNED_INT8,1,"copyi"},{CL_RGBA,CL_SIGNED_INT16,2,"copyi"},{CL_RGBA,CL_SIGNED_INT32,4,"copyi"},
    {CL_RGBA,CL_UNSIGNED_INT8,1,"copyu"},{CL_RGBA,CL_UNSIGNED_INT16,2,"copyu"},{CL_RGBA,CL_UNSIGNED_INT32,4,"copyu"},
    {CL_RGBA,CL_HALF_FLOAT,2,"copyf"},{CL_RGBA,CL_FLOAT,4,"copyf"},{CL_BGRA,CL_UNORM_INT8,1,"copyf"}};
  unsigned tested=0,errors=0;
  for(cl_mem_flags access:{CL_MEM_READ_ONLY,CL_MEM_WRITE_ONLY,CL_MEM_READ_WRITE,CL_MEM_KERNEL_READ_AND_WRITE}){
    const bool same=access==CL_MEM_KERNEL_READ_AND_WRITE;
    if(same&&!number<cl_uint>(CL_DEVICE_MAX_READ_WRITE_IMAGE_ARGS))continue;
    for(cl_mem_object_type kind:{CL_MEM_OBJECT_IMAGE1D,CL_MEM_OBJECT_IMAGE1D_ARRAY,CL_MEM_OBJECT_IMAGE1D_BUFFER,CL_MEM_OBJECT_IMAGE2D,CL_MEM_OBJECT_IMAGE2D_ARRAY,CL_MEM_OBJECT_IMAGE3D}){
      if(kind==CL_MEM_OBJECT_IMAGE3D&&access!=CL_MEM_READ_ONLY&&query(CL_DEVICE_EXTENSIONS).find("cl_khr_3d_image_writes")==string::npos)continue;
      cl_uint count=0;check(clGetSupportedImageFormats(ctx,access,kind,0,nullptr,&count),"count");
      vector<cl_image_format> formats(count);
      if(count)check(clGetSupportedImageFormats(ctx,access,kind,count,formats.data(),nullptr),"formats");
      for(auto f:required){
        if(same&&(f.type==CL_UNORM_INT16||f.order==CL_BGRA))continue;
        for(auto order:{f.order,cl_channel_order(CL_R)}){
          if(!same&&order==CL_R)continue;
          ++tested;
          if(none_of(formats.begin(),formats.end(),[&](auto v){return v.image_channel_order==order&&v.image_channel_data_type==f.type;})){
            cout<<"missing "<<access<<" "<<kind<<" "<<order<<" "<<f.type<<endl;++errors;
          }
        }
      }
    }
  }
  cout<<"format queries "<<tested<<" omissions "<<errors<<endl;
  auto run=[&](const char* name,cl_mem src,cl_mem dst,unsigned dim,size_t *shape){
    auto k=clCreateKernel(prog,name,&rc);check(rc,name);check(clSetKernelArg(k,0,sizeof src,&src),"src arg");check(clSetKernelArg(k,1,sizeof dst,&dst),"dst arg");
    for(int i=0;i<4;i++)check(clEnqueueNDRangeKernel(q,k,dim,nullptr,shape,nullptr,0,nullptr,nullptr),"dispatch");
    check(clFinish(q),"finish");check(clReleaseKernel(k),"release");
  };
  size_t origin[3]{};
  for(auto f:required){
    cl_image_desc d{};d.image_type=CL_MEM_OBJECT_IMAGE2D;d.image_width=256;d.image_height=128;
    cl_image_format fmt{f.order,f.type};
    const unsigned channels=d.image_width*d.image_height*4;
    vector<uint8_t> input(channels*f.bytes),out(input.size());size_t dims[]={d.image_width,d.image_height,1};
    for(unsigned i=0;i<channels;i++){
      uint32_t value=(i*5741u+7u)^((i*1251u)<<16);
      if(f.type==CL_HALF_FLOAT)value=0x3400u+(value&0x3ffu);
      if(f.type==CL_FLOAT)value=0x3f000000u+(value&0x7fffffu);
      memcpy(&input[i*f.bytes],&value,f.bytes);
    }
    auto src=clCreateImage(ctx,CL_MEM_READ_ONLY|CL_MEM_COPY_HOST_PTR,&fmt,&d,input.data(),&rc);check(rc,"src");
    auto dst=clCreateImage(ctx,CL_MEM_WRITE_ONLY,&fmt,&d,nullptr,&rc);check(rc,"dst");
    run(f.kernel,src,dst,2,dims);
    check(clEnqueueReadImage(q,dst,CL_TRUE,origin,dims,0,0,out.data(),0,nullptr,nullptr),"download");
    const unsigned map[]={1,0,3,2};
    for(unsigned i=0;i<channels;i++){
      unsigned j=f.order==CL_BGRA?((i&~3u)+map[i%4]):(i^3u);
      if(memcmp(&out[i*f.bytes],&input[j*f.bytes],f.bytes)){cout<<"mismatch "<<f.order<<" "<<f.type<<" at "<<i<<endl;++errors;break;}
    }
    check(clReleaseMemObject(src),"release");check(clReleaseMemObject(dst),"release");
  }
  cout<<"11 RGBA/BGRA image kernels checked, total errors "<<errors<<endl;
  for(bool buffer:{false,true}){
    cl_image_desc d{};d.image_type=buffer?CL_MEM_OBJECT_IMAGE1D_BUFFER:CL_MEM_OBJECT_IMAGE2D_ARRAY;
    d.image_width=buffer?65536:16;d.image_height=buffer?0:2;d.image_array_size=buffer?0:2048;
    size_t dims[]={d.image_width,buffer?1u:2u,buffer?1u:2048u};
    cl_image_format fmt{CL_RGBA,CL_UNSIGNED_INT8};
    vector<uint32_t> data(65536),out(65536);
    for(unsigned i=0;i<data.size();++i)data[i]=i*2654435761u;
    cl_mem a{},b{};
    if(buffer){a=clCreateBuffer(ctx,CL_MEM_READ_ONLY|CL_MEM_COPY_HOST_PTR,data.size()*4,data.data(),&rc);check(rc,"buffer");d.buffer=a;}
    auto src=clCreateImage(ctx,CL_MEM_READ_ONLY|(buffer?0:CL_MEM_COPY_HOST_PTR),&fmt,&d,buffer?nullptr:data.data(),&rc);check(rc,"wide src");
    if(buffer){b=clCreateBuffer(ctx,CL_MEM_WRITE_ONLY,data.size()*4,nullptr,&rc);check(rc,"buffer");d.buffer=b;}
    auto dst=clCreateImage(ctx,CL_MEM_WRITE_ONLY,&fmt,&d,nullptr,&rc);check(rc,"wide dst");
    run(buffer?"buffer_copy":"layers",src,dst,buffer?1:3,dims);
    if(buffer)check(clEnqueueReadBuffer(q,b,CL_TRUE,0,out.size()*4,out.data(),0,nullptr,nullptr),"read buffer");
    else check(clEnqueueReadImage(q,dst,CL_TRUE,origin,dims,0,0,out.data(),0,nullptr,nullptr),"read layers");
    for(unsigned i=0;i<data.size();i++)require(out[i]==(data[i^(buffer?65535u:65504u)]^0x7b7b7b7bu),"array/buffer value "+to_string(i));
    for(auto item:{src,dst,a,b})if(item)check(clReleaseMemObject(item),"release");
    cout<<"PASS "<<(buffer?"65536 buffer pixels":"2048 image layers")<<endl;
  }
  for(cl_mem_flags flags:{CL_MEM_WRITE_ONLY,CL_MEM_READ_WRITE}){
    cl_image_desc d{};d.image_type=CL_MEM_OBJECT_IMAGE1D_BUFFER;d.image_width=65536;
    cl_image_format f{CL_BGRA,CL_UNORM_INT8};
    vector<uint8_t> in(65536*4),out(in.size());
    for(unsigned i=0;i<in.size();i++)in[i]=(i*73u)^(i>>7u);
    auto a=clCreateBuffer(ctx,CL_MEM_READ_ONLY|CL_MEM_COPY_HOST_PTR,in.size(),in.data(),&rc);check(rc,"src backing");
    auto b=clCreateBuffer(ctx,flags,out.size(),nullptr,&rc);check(rc,"dst backing");
    d.buffer=a;
    auto src=clCreateImage(ctx,CL_MEM_READ_ONLY,&f,&d,nullptr,&rc);check(rc,"BGRA input");
    d.buffer=b;
    auto dst=clCreateImage(ctx,flags,&f,&d,nullptr,&rc);check(rc,"BGRA output");
    run("bgra",src,dst,1,&d.image_width);
    check(clEnqueueReadBuffer(q,b,CL_TRUE,0,out.size(),out.data(),0,nullptr,nullptr),"read BGRA");
    for(unsigned i=0;i<in.size();i++){
      unsigned index=((65535u-(i/4u))*4u)+((i%4u)^1u);
      if(out[i]!=in[index])throw runtime_error("BGRA order at "+to_string(i)+" expected "+to_string(in[index])+" got "+to_string(out[i]));
    }
    for(auto mem:{src,dst,a,b})check(clReleaseMemObject(mem),"release");
    cout<<"PASS BGRA access "<<flags<<" 65536 pixels"<<endl;
  }
  check(clReleaseProgram(prog),"program release");check(clReleaseCommandQueue(q),"queue release");check(clReleaseContext(ctx),"context release");
  require(!errors,"format errors");cout<<"PASS required image formats and shapes"<<endl;
}catch(const exception&e){cerr<<e.what()<<endl;return 1;}
