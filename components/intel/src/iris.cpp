// Run explicitly from an Intel graphical login. Refuse CPU rendering for hardware results.
#include <vulkan/vulkan.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <vector>
int main(){
    for(auto k:{"MESA_VK_VERSION_OVERRIDE","MESA_GL_VERSION_OVERRIDE","MESA_EXTENSION_OVERRIDE",
                "MESA_LOADER_DRIVER_OVERRIDE","LIBGL_ALWAYS_SOFTWARE","GALLIUM_DRIVER","LD_PRELOAD"})
        if(getenv(k)){fprintf(stderr,"Unset %s first\n",k);return 64;}
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;
    VkInstance vk{};
    if(vkCreateInstance(&ci,nullptr,&vk)!=VK_SUCCESS)return 2;
    uint32_t n=0;
    if(vkEnumeratePhysicalDevices(vk,&n,nullptr)!=VK_SUCCESS||!n)return 3;
    std::vector<VkPhysicalDevice> devices(n);
    if(vkEnumeratePhysicalDevices(vk,&n,devices.data())!=VK_SUCCESS)return 4;
    bool iris=false;
    for(auto gpu:devices){
        VkPhysicalDeviceProperties p{};
        vkGetPhysicalDeviceProperties(gpu,&p);
        VkPhysicalDeviceBufferDeviceAddressFeatures bda{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
        VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};f.pNext=&bda;
        vkGetPhysicalDeviceFeatures2(gpu,&f);
        printf("%s %04x:%04x api=%u.%u.%u shaderInt64=%u bufferDeviceAddress=%u\n",p.deviceName,
            p.vendorID,p.deviceID,VK_VERSION_MAJOR(p.apiVersion),VK_VERSION_MINOR(p.apiVersion),
            VK_VERSION_PATCH(p.apiVersion),f.features.shaderInt64,bda.bufferDeviceAddress);
        iris|=p.vendorID==0x8086&&p.deviceID==0x0a2e&&p.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    }
    vkDestroyInstance(vk,nullptr);
    if(!iris){puts("No physical Iris 5100 detected");return 5;}
    EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if(!eglInitialize(d,nullptr,nullptr)||!eglBindAPI(EGL_OPENGL_API))return 6;
    EGLConfig cfg{};EGLint count=0;
    const EGLint attr[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_NONE};
    if(!eglChooseConfig(d,attr,&cfg,1,&count)||!count)return 7;
    const EGLint core[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,3,EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    auto ctx=eglCreateContext(d,cfg,EGL_NO_CONTEXT,core);
    if(!ctx||!eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,ctx))return 8;
    auto renderer=reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    if(!renderer)return 9;
    printf("OpenGL %s renderer %s\n",glGetString(GL_VERSION),renderer);
    bool hw=strstr(renderer,"Intel")&&(strstr(renderer,"5100")||strstr(renderer,"Haswell")||strstr(renderer,"HSW"));
    eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroyContext(d,ctx);eglTerminate(d);
    return hw?0:10;
}
