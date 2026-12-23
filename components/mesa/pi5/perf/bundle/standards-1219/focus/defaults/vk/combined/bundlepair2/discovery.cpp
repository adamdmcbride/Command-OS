// SPDX-License-Identifier: MIT
// Discovery only. The supervisor checks hashes, render identity and reset counters.
#define GL_GLEXT_PROTOTYPES 1
#define CL_TARGET_OPENCL_VERSION 300
#include <GL/glcorearb.h>
#include <CL/cl.h>
#include <vulkan/vulkan.h>
#include <link.h>
#include <string>
#include <vector>
#include <cerrno>
#include "defaults.hpp"
#include "device.hpp"
#define EXPECT(x) do { if (!(x)) { std::fprintf(stderr,"DISCOVERY_REFUSED %d %s\n",__LINE__,#x); std::exit(2); } } while(0)

static void mapped(const std::string &file) {
    struct Match { struct stat wanted; unsigned hits; } match{};
    EXPECT(!stat(file.c_str(),&match.wanted) && S_ISREG(match.wanted.st_mode));
    dl_iterate_phdr([](dl_phdr_info *obj, size_t, void *data) {
        auto &m=*static_cast<Match*>(data);
        struct stat s{};
        if (obj->dlpi_name && !stat(obj->dlpi_name,&s) &&
            m.wanted.st_ino==s.st_ino && m.wanted.st_dev==s.st_dev) ++m.hits;
        return 0;
    },&match);
    if (match.hits!=1) std::fprintf(stderr,"EXPECTED_PROVIDER %s\n",file.c_str());
    EXPECT(match.hits==1);
}
static const std::string graphics="/opt/command-os/mesa-next-b47f8edd3bfe/lib/";
static void query_gl(bool es) {
#ifdef OFFLINE_ONLY
    auto d=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
    EXPECT(d && eglInitialize(d,nullptr,nullptr));
#else
    auto d=headless_v3d::initialize();
#endif
    EXPECT(eglBindAPI(es?EGL_OPENGL_ES_API:EGL_OPENGL_API));
    const EGLint desktop[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,6,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    const EGLint mobile[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,2,EGL_NONE};
    auto c=eglCreateContext(d,EGL_NO_CONFIG_KHR,EGL_NO_CONTEXT,es?mobile:desktop);
    EXPECT(c && eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,c));
    mapped(graphics+"libgallium-27.0.0-devel.so");
    mapped(graphics+"libEGL_mesa.so.0");
    auto text=[](GLenum key) {
        auto val=glGetString(key);
        EXPECT(val);
        return std::string(reinterpret_cast<const char*>(val));
    };
    const auto ver=text(GL_VERSION),lang=text(GL_SHADING_LANGUAGE_VERSION);
    EXPECT(text(GL_RENDERER)=="V3D 7.1.10.2");
    EXPECT(ver.find("Mesa 27.0.0-devel (git-5040b58efe)")!=std::string::npos);
    EXPECT(ver.find(es?"OpenGL ES 3.2 ":"4.6 (Core Profile) ")==0);
    EXPECT(lang.find(es?"OpenGL ES GLSL ES 3.20":"4.60")==0);
    EXPECT(glGetError()==GL_NO_ERROR);
    EXPECT(eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    EXPECT(eglDestroyContext(d,c) && eglTerminate(d) && eglReleaseThread());
    std::printf("PROFILE %s language=%s\n",ver.c_str(),lang.c_str());
}
static void query_vk() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion=VK_API_VERSION_1_4;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo=&app;
    VkInstance inst{};
    EXPECT(vkCreateInstance(&ci,nullptr,&inst)==VK_SUCCESS && inst);
    uint32_t count=1;
    VkPhysicalDevice dev{};
    EXPECT(vkEnumeratePhysicalDevices(inst,&count,&dev)==VK_SUCCESS && count==1 && dev);
    mapped(graphics+"libvulkan_broadcom.so");
    VkPhysicalDeviceProperties p{};
    vkGetPhysicalDeviceProperties(dev,&p);
    EXPECT(p.vendorID==0x14e4 && !strcmp(p.deviceName,"V3D 7.1.10.2"));
    EXPECT(p.apiVersion==VK_MAKE_API_VERSION(0,1,4,370));
    EXPECT(vkEnumerateDeviceExtensionProperties(dev,nullptr,&count,nullptr)==VK_SUCCESS);
    EXPECT(count>0 && count<1024);
    std::vector<VkExtensionProperties> exts(count);
    EXPECT(vkEnumerateDeviceExtensionProperties(dev,nullptr,&count,exts.data())==VK_SUCCESS);
    bool rt=false,host=false;
    for(const auto &e:exts) {
        rt|=!strcmp(e.extensionName,VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME);
        host|=!strcmp(e.extensionName,VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME);
    }
    EXPECT(rt);
    std::printf("VULKAN 1.4.370 rt=1 host=%u uuid=",unsigned(host));
    for(auto b:p.pipelineCacheUUID) std::printf("%02x",unsigned(b));
    std::puts("");
    vkDestroyInstance(inst,nullptr);
}
static void query_cl() {
    cl_uint n=0;
    cl_platform_id platform{};
    cl_device_id dev{};
    EXPECT(!clGetPlatformIDs(1,&platform,&n) && n==1 && platform);
    EXPECT(!clGetDeviceIDs(platform,CL_DEVICE_TYPE_ALL,1,&dev,&n) && n==1 && dev);
    for(const char *f:{"command-rusticl.so","libRusticlOpenCL.so.1","libLLVM.so.19.1","libclang-cpp.so.19.1",
        "libLLVMSPIRVLib.so.19.1","libedit.so.2","libtinfo.so.6","libxml2.so.2","libz3.so.4"})
        mapped(std::string("/opt/command-os/rusticl-de4ef02374f7/lib/")+f);
    char buf[256]{};
    EXPECT(!clGetPlatformInfo(platform,CL_PLATFORM_NAME,sizeof(buf),buf,nullptr) && !strcmp(buf,"rusticl"));
    EXPECT(!clGetDeviceInfo(dev,CL_DEVICE_NAME,sizeof(buf),buf,nullptr) && !strcmp(buf,"V3D 7.1.10.2"));
    EXPECT(!clGetDeviceInfo(dev,CL_DEVICE_VERSION,sizeof(buf),buf,nullptr) && !strncmp(buf,"OpenCL 3.1 ",11));
    cl_device_type type{};
    cl_bool available{};
    EXPECT(!clGetDeviceInfo(dev,CL_DEVICE_TYPE,sizeof(type),&type,nullptr) && type==CL_DEVICE_TYPE_GPU);
    EXPECT(!clGetDeviceInfo(dev,CL_DEVICE_COMPILER_AVAILABLE,sizeof(available),&available,nullptr) && available);
    std::printf("COMPUTE %s compiler=1\n",buf);
}
int main(int argc,char **argv) {
    if(argc!=2 || !no_overrides()) return 64;
    for(const char *key:{"MESA_EXTENSION_OVERRIDE","MESA_GL_VERSION_OVERRIDE","MESA_GLES_VERSION_OVERRIDE",
        "MESA_GLSL_VERSION_OVERRIDE","MESA_VK_VERSION_OVERRIDE","MESA_VK_DEVICE_SELECT","DRI_PRIME","V3D_DEBUG",
        "DISPLAY","WAYLAND_DISPLAY","EGL_PLATFORM"}) if(getenv(key)) return 64;
#ifdef OFFLINE_ONLY
    if (!access("/dev/dri",F_OK) || errno!=ENOENT) return 64;
    mapped("/libv3d_noop_drm_shim.so");
    std::puts("OFFLINE_ONLY");
#else
    struct stat s{};
    if (getuid()!=1000 || geteuid()!=getuid() || getgid()!=1000 || getegid()!=getgid() ||
        lstat("/dev/dri/renderD128",&s) || !S_ISCHR(s.st_mode) || s.st_rdev!=makedev(226,128)) return 64;
#endif
    std::string mode=argv[1];
    if(mode=="gl" || mode=="es") query_gl(mode=="es");
    else if(mode=="vk") query_vk();
    else if(mode=="cl") query_cl();
    else return 64;
    std::printf("DISCOVERY_OK api=%s\n",argv[1]);
}
