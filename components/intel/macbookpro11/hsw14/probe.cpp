// Minimal passive device and offscreen context check for the Intel Mac.
// Only the dynamic loader and the target's public APIs are needed.
using U=unsigned;
using P=void*;
struct Instance {
    U type;
    const void* next;
    U flags;
    const void* app;
    U layers;
    const char** layerNames;
    U extensions;
    const char** names;
};
struct Properties { U api,driver,vendor,device,type;char name[256];char padding[4096]; };
extern "C" {
int open(const char*,int,...);
int close(int);
int printf(const char*,...);
[[noreturn]] void exit(int);
P fopen(const char*,const char*);
char* fgets(char*,int,P);
char* strstr(const char*,const char*);
char* strchr(const char*,int);
int vkCreateInstance(const Instance*,P,P*);
int vkEnumeratePhysicalDevices(P,U*,P*);
void vkGetPhysicalDeviceProperties(P,Properties*);
void vkDestroyInstance(P,P);
P gbm_create_device(int);
void gbm_device_destroy(P);
P eglGetPlatformDisplay(U,P,const long*);
U eglInitialize(P,int*,int*);
U eglTerminate(P);
U eglBindAPI(U);
P eglCreateContext(P,P,P,const int*);
U eglMakeCurrent(P,P,P,P);
U eglDestroyContext(P,P);
const char* glGetString(U);
}
static int check(){
    int fd=open("/dev/dri/renderD128",2);
    if(fd<0)return 1;
    P dev=gbm_create_device(fd);
    printf("GBM %s\n",dev?"ready":"FAILED");
    bool ok=dev;
    P display=dev?eglGetPlatformDisplay(0x31d7,dev,nullptr):nullptr;
    P ctx=nullptr;
    if(display && eglInitialize(display,nullptr,nullptr) && eglBindAPI(0x30a2))
        ctx=eglCreateContext(display,nullptr,nullptr,nullptr);
    if(ctx && eglMakeCurrent(display,nullptr,nullptr,ctx)){
        auto name=glGetString(0x1f01), version=glGetString(0x1f02);
        printf("GL %s %s\n",name,version);
        ok=ok && strstr(name,"Iris") && strstr(version,"27.0.0-devel");
    }else{printf("EGL/GL FAILED\n");ok=false;}
    Instance info{};info.type=1;
    P vk=nullptr;
    if(!vkCreateInstance(&info,nullptr,&vk)){
        P gpu[8]{};U n=8;
        if(!vkEnumeratePhysicalDevices(vk,&n,gpu) && n==1){
            Properties props{};
            vkGetPhysicalDeviceProperties(gpu[0],&props);
            printf("Vulkan %s %04x:%04x\n",props.name,props.vendor,props.device);
            ok=ok && props.vendor==0x8086 && props.device==0x0a2e;
        }else {printf("Vulkan device count %u\n",n);ok=false;}
    }else {printf("Vulkan FAILED\n");ok=false;}
    auto maps=fopen("/proc/self/maps","r");
    if(!maps)return 2;
    char line[1024];U seen=0;
    while(fgets(line,sizeof line,maps)){
        if(!strstr(line,"r-xp"))continue;
        auto p=strchr(line,'/');
        if(!p)continue;
        const char* libs[]={"libGLX_mesa.","libEGL_mesa.","libgallium-","libvulkan_intel_hasvk.","libgbm.","dri_gbm."};
        for(U i=0;i<6;++i)if(strstr(p,libs[i])){
            printf("map %s",p);
            if(!strstr(p,"/opt/command-os/"))ok=false;
            seen|=1<<i;
        }
    }
    if(vk)vkDestroyInstance(vk,nullptr);
    if(ctx){eglMakeCurrent(display,nullptr,nullptr,nullptr);eglDestroyContext(display,ctx);}
    if(display)eglTerminate(display);
    if(dev)gbm_device_destroy(dev);
    close(fd);
    return ok && (seen&62)==62 ? 0:3;
}
extern "C" __attribute__((force_align_arg_pointer,noreturn)) void start(){exit(check());}
