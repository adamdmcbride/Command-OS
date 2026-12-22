// Intel Command OS. Verify actual driver loading and pixel storage on the test VM.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <array>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>
static void require(bool ok,const char* msg) { if(!ok) throw std::runtime_error(msg); }
static void glTest() {
    EGLDisplay display=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
    require(eglInitialize(display,nullptr,nullptr)&&eglBindAPI(EGL_OPENGL_API),"EGL");
    EGLint options[]={EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,
        EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_NONE};
    EGLConfig cfg{};
    EGLint count=0;
    require(eglChooseConfig(display,options,&cfg,1,&count)&&count==1,"EGL config");
    EGLint size[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
    EGLSurface surface=eglCreatePbufferSurface(display,cfg,size);
    EGLint ctxArgs[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,6,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    auto ctx=eglCreateContext(display,cfg,EGL_NO_CONTEXT,ctxArgs);
    require(ctx&&surface&&eglMakeCurrent(display,surface,surface,ctx),"GL core context");
    auto version=reinterpret_cast<const char*>(glGetString(GL_VERSION));
    std::cout<<"OpenGL "<<(version?version:"missing")<<" renderer "<<glGetString(GL_RENDERER)<<std::endl;
    require(version&&std::strstr(version,"Mesa 26.3.2"),"wrong Mesa loaded");
    glClearColor(1,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(4,4,8,8);
    glClearColor(0,1,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    std::array<unsigned char,1024> data{};
    glReadPixels(0,0,16,16,GL_RGBA,GL_UNSIGNED_BYTE,data.data());
    require(glGetError()==GL_NO_ERROR,"GL read");
    for(int y=0;y<16;++y)for(int x=0;x<16;++x) {
        bool inner=x>=4&&x<12&&y>=4&&y<12;
        auto p=&data[(16*y+x)*4];
        require(p[0]==(inner?0:255)&&p[1]==(inner?255:0)&&!p[2]&&p[3]==255,"GL pixel");
    }
    eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroyContext(display,ctx);
    eglDestroySurface(display,surface);
    eglTerminate(display);
    std::cout<<"PASS 256 GL pixels"<<std::endl;
}
static void vkTest(){
    uint32_t loader=0;
    require(vkEnumerateInstanceVersion(&loader)==VK_SUCCESS,"loader");
    std::cout<<"Vulkan loader "<<VK_VERSION_MAJOR(loader)<<'.'<<VK_VERSION_MINOR(loader)<<'.'<<VK_VERSION_PATCH(loader)<<std::endl;
    require(loader==VK_MAKE_API_VERSION(0,1,4,371),"loader version");
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion=VK_API_VERSION_1_3;
    VkInstanceCreateInfo spec{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    spec.pApplicationInfo=&app;
    VkInstance instance{};
    require(vkCreateInstance(&spec,nullptr,&instance)==VK_SUCCESS,"create instance");
    uint32_t n=0;
    require(vkEnumeratePhysicalDevices(instance,&n,nullptr)==VK_SUCCESS&&n,"device count");
    std::vector<VkPhysicalDevice> devices(n);
    require(vkEnumeratePhysicalDevices(instance,&n,devices.data())==VK_SUCCESS,"device list");
    VkPhysicalDevice gpu=devices.front();
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(gpu,&props);
    auto version=props.apiVersion;
    std::cout<<"Vulkan device "<<props.deviceName<<" API "<<VK_VERSION_MAJOR(version)<<'.'<<VK_VERSION_MINOR(version)<<'.'<<VK_VERSION_PATCH(version)<<std::endl;
    require(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU,"expected VM software Vulkan");
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,families.data());
    uint32_t q=0;
    while(q<n&&!(families[q].queueFlags&VK_QUEUE_GRAPHICS_BIT)) ++q;
    require(q<n,"graphics queue");
    float priority=1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex=q; qi.queueCount=1; qi.pQueuePriorities=&priority;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;
    VkDevice dev{};
    require(vkCreateDevice(gpu,&di,nullptr,&dev)==VK_SUCCESS,"logical device");
    VkQueue queue{};vkGetDeviceQueue(dev,q,0,&queue);
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size=4096;bi.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buffer{};
    require(vkCreateBuffer(dev,&bi,nullptr,&buffer)==VK_SUCCESS,"buffer");
    VkMemoryRequirements req{};vkGetBufferMemoryRequirements(dev,buffer,&req);
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(gpu,&memory);
    const uint32_t flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t idx=0;
    for(;idx<memory.memoryTypeCount;++idx)
        if((req.memoryTypeBits&(1u<<idx))&&(memory.memoryTypes[idx].propertyFlags&flags)==flags)break;
    require(idx<memory.memoryTypeCount,"coherent memory");
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize=req.size;ai.memoryTypeIndex=idx;
    VkDeviceMemory mem{};
    require(vkAllocateMemory(dev,&ai,nullptr,&mem)==VK_SUCCESS&&vkBindBufferMemory(dev,buffer,mem,0)==VK_SUCCESS,"allocate and bind");
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.queueFamilyIndex=q;
    VkCommandPool pool{};require(vkCreateCommandPool(dev,&pi,nullptr,&pool)==VK_SUCCESS,"command pool");
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.commandBufferCount=1;
    VkCommandBuffer cb{};require(vkAllocateCommandBuffers(dev,&ca,&cb)==VK_SUCCESS,"commands");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    require(vkBeginCommandBuffer(cb,&begin)==VK_SUCCESS,"record");
    vkCmdFillBuffer(cb,buffer,0,2048,0x13579bdf);
    vkCmdFillBuffer(cb,buffer,2048,2048,0xfdb97531);
    VkMemoryBarrier bar{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    bar.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;bar.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&bar,0,nullptr,0,nullptr);
    require(vkEndCommandBuffer(cb)==VK_SUCCESS,"end");
    VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};sub.commandBufferCount=1;sub.pCommandBuffers=&cb;
    require(vkQueueSubmit(queue,1,&sub,VK_NULL_HANDLE)==VK_SUCCESS&&vkQueueWaitIdle(queue)==VK_SUCCESS,"submit");
    void *mapped=nullptr;require(vkMapMemory(dev,mem,0,4096,0,&mapped)==VK_SUCCESS,"map");
    for(unsigned i=0;i<1024;++i)require(static_cast<uint32_t*>(mapped)[i]==(i<512?0x13579bdfu:0xfdb97531u),"Vulkan readback");
    vkUnmapMemory(dev,mem);vkDestroyCommandPool(dev,pool,nullptr);vkDestroyBuffer(dev,buffer,nullptr);
    vkFreeMemory(dev,mem,nullptr);vkDestroyDevice(dev,nullptr);vkDestroyInstance(instance,nullptr);
    std::cout<<"PASS 4096 Vulkan transfer bytes"<<std::endl;
}
int main() try {
    auto driver=dlopen("libvulkan_intel_hasvk.so",RTLD_NOW|RTLD_LOCAL);
    if(!driver) std::cerr<<dlerror()<<std::endl;
    require(driver&&dlsym(driver,"vk_icdGetInstanceProcAddr"),"HasVK ICD load");
    std::cout<<"PASS HasVK entry point, no physical Intel GPU test"<<std::endl;
    glTest();
    vkTest();
    return 0;
} catch(const std::exception& ex) {
    std::cerr<<"GRAPHICS FAIL "<<ex.what()<<" EGL error "<<std::hex<<eglGetError()<<std::endl;
    return 1;
}
