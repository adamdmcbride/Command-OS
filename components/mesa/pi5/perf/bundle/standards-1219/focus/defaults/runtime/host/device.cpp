// SPDX-License-Identifier: MIT
// Private native trial. Requires an independently verified and isolated parent.

#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cstdint>
#include <array>
#include <vector>
#define MUST(t) do {if(!(t)){fprintf(stderr,"REJECT %d %s\n",__LINE__,#t);return 2;}}while(0)
#define OK(t) do {VkResult rc=(t);if(rc!=VK_SUCCESS){fprintf(stderr,"VK %d %s %d\n",__LINE__,#t,int(rc));return 3;}}while(0)

#include <fstream>
#include <string>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include "seal.hpp"
extern bool bind_physical();
extern bool bind_logical();
extern bool stage_checkpoint(unsigned, unsigned);
static constexpr const char *manifest="/run/command-clear40/icd.json";
static constexpr const char *driver="/run/command-clear40/driver.so";
// The trusted parent verifies hashes and binds these two files read-only.
// Confirm the executable mapping matches the sealed inode, not just its name.
static bool mapped(){
    struct stat s{};
    if (!stage40::verify() || lstat(driver,&s)) return false;
    std::ifstream f("/proc/self/maps");
    std::string line;
    while(std::getline(f,line)){
        char perm[5]{};
        unsigned maj=0,min=0;
        unsigned long long ino=0;
        int at=0;
        if(sscanf(line.c_str(),"%*s %4s %*s %x:%x %llu %n",perm,&maj,&min,&ino,&at)==4 &&
           !strcmp(perm,"r-xp") && s.st_ino==ino && major(s.st_dev)==maj && minor(s.st_dev)==min &&
           at>0 && !strcmp(driver,line.c_str()+at)) return true;
    }
    return false;
}

#include <fcntl.h>
template<class T> static T info(VkStructureType tag){ T v{}; v.sType=tag; return v; }
constexpr uint32_t bytes = 65536;
constexpr uint32_t words = bytes / sizeof(uint32_t);
constexpr auto host_bit = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
constexpr VkBufferUsageFlags usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;

struct Trial {
    VkInstance instance{};
    VkDevice dev{};
    VkCommandPool pool{};
    VkFence fence{};
    VkBuffer buffer[2]{};
    VkDeviceMemory memory[2]{};
    void *map[2]{};
    void *pages{};
    int fd=-1;
    void close_resources() {
        if(fd>=0) { close(fd); fd=-1; }
        if(dev) {
            if(fence) vkDestroyFence(dev,fence,nullptr);
            if(pool) vkDestroyCommandPool(dev,pool,nullptr);
            for(unsigned i=0;i<2;i++){
                if(map[i]) vkUnmapMemory(dev,memory[i]);
                if(buffer[i]) vkDestroyBuffer(dev,buffer[i],nullptr);
                if(memory[i]) vkFreeMemory(dev,memory[i],nullptr);
            }
            vkDestroyDevice(dev,nullptr);
            dev=VK_NULL_HANDLE;
        }
        std::free(pages); pages=nullptr;
        if(instance) { vkDestroyInstance(instance,nullptr); instance=VK_NULL_HANDLE; }
    }
    ~Trial(){close_resources();}
};

static bool external_ok(VkPhysicalDevice pd,bool indirect) {
    auto q=info<VkPhysicalDeviceExternalBufferInfo>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO);
    q.handleType=host_bit;
    q.usage=usage;
    if(indirect) q.usage|=VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    auto reply=info<VkExternalBufferProperties>(VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES);
    vkGetPhysicalDeviceExternalBufferProperties(pd,&q,&reply);
    auto &m=reply.externalMemoryProperties;
    return m.compatibleHandleTypes==host_bit && !m.exportFromImportedHandleTypes &&
           m.externalMemoryFeatures==(indirect?0u:unsigned(VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT));
}

static int allocate(Trial &t,VkDeviceSize page) {
    auto ptr=reinterpret_cast<PFN_vkGetMemoryHostPointerPropertiesEXT>(
        vkGetDeviceProcAddr(t.dev,"vkGetMemoryHostPointerPropertiesEXT"));
    MUST(ptr);
    for(unsigned i=0;i<2;i++){
        auto ext=info<VkExternalMemoryBufferCreateInfo>(VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO);
        ext.handleTypes=host_bit;
        auto shape=info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        shape.size=bytes; shape.usage=usage; shape.pNext=i?nullptr:&ext;
        auto request=info<VkDeviceBufferMemoryRequirements>(VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS);
        request.pCreateInfo=&shape;
        auto predicted=info<VkMemoryRequirements2>(VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2);
        vkGetDeviceBufferMemoryRequirements(t.dev,&request,&predicted);
        OK(vkCreateBuffer(t.dev,&shape,nullptr,&t.buffer[i]));
        VkMemoryRequirements r{};
        vkGetBufferMemoryRequirements(t.dev,t.buffer[i],&r);
        const auto &p=predicted.memoryRequirements;
        MUST(r.size==p.size && r.alignment==p.alignment && r.memoryTypeBits==p.memoryTypeBits);
        MUST(r.size>=bytes+64 && r.size<=1048576 && r.alignment && !(r.alignment&(r.alignment-1)));
        auto ai=info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        ai.allocationSize=r.size;
        auto imp=info<VkImportMemoryHostPointerInfoEXT>(VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT);
        if(i==0){
            MUST(r.memoryTypeBits==4);
            ai.memoryTypeIndex=2;
            ai.allocationSize=(r.size+page-1)&~(page-1);
            MUST(ai.allocationSize>=r.size && ai.allocationSize-r.size<page && ai.allocationSize%page==0);
            MUST(!posix_memalign(&t.pages,page,ai.allocationSize) && t.pages);
            std::memset(t.pages,0,ai.allocationSize);
            auto hp=info<VkMemoryHostPointerPropertiesEXT>(VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT);
            OK(ptr(t.dev,host_bit,t.pages,&hp));
            MUST(hp.memoryTypeBits==4 && (hp.memoryTypeBits&r.memoryTypeBits)==4);
            imp.handleType=host_bit; imp.pHostPointer=t.pages;
            ai.pNext=&imp;
        } else MUST(r.memoryTypeBits&1);
        OK(vkAllocateMemory(t.dev,&ai,nullptr,&t.memory[i]));
        OK(vkBindBufferMemory(t.dev,t.buffer[i],t.memory[i],0));
        OK(vkMapMemory(t.dev,t.memory[i],0,VK_WHOLE_SIZE,0,&t.map[i]));
        MUST(t.map[i] && (i?t.map[i]!=t.pages:t.map[i]==t.pages));
        std::printf("HOST_BUFFER index=%u type=%u mask=%x required=%llu allocated=%llu\n",i,
            ai.memoryTypeIndex,r.memoryTypeBits,(unsigned long long)r.size,(unsigned long long)ai.allocationSize);
    }
    return 0;
}

static int transfer(Trial &t,uint32_t family) {
    VkQueue queue{};
    vkGetDeviceQueue(t.dev,family,0,&queue);
    MUST(queue);
    auto pc=info<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    pc.queueFamilyIndex=family; pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    OK(vkCreateCommandPool(t.dev,&pc,nullptr,&t.pool));
    auto ca=info<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    ca.commandPool=t.pool; ca.commandBufferCount=1; ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    VkCommandBuffer cmd{};
    OK(vkAllocateCommandBuffers(t.dev,&ca,&cmd));
    auto fc=info<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    OK(vkCreateFence(t.dev,&fc,nullptr,&t.fence));
    auto range=info<VkMappedMemoryRange>(VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE);
    range.memory=t.memory[0]; range.size=VK_WHOLE_SIZE;
    auto sub=info<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    sub.commandBufferCount=1; sub.pCommandBuffers=&cmd;
    t.fd=open("words.bin",O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
    MUST(t.fd>=0);
    std::array<uint32_t,words> expected{},actual{};
    for(unsigned step=1;step<=10;step++){
        const unsigned src=(step-1)%2,dst=1-src;
        if(step>1){
            OK(vkResetFences(t.dev,1,&t.fence));
            OK(vkResetCommandBuffer(cmd,0));
        }
        for(uint32_t j=0;j<words;j++){
            const uint32_t v=(0xa5000000u ^ ((step-1)/2*0x45d9f3bu)) ^ (j*2654435761u);
            expected[j]=src?~v:v;
            // Invert the actual coherent readback for the return trip.
            actual[j]=src?~actual[j]:v;
        }
        std::memcpy(t.map[src],actual.data(),bytes);
        for(auto &v:actual) v=~v;
        std::memcpy(t.map[dst],actual.data(),bytes);
        // Type 0 is coherent. Always clean the entire imported mapping,
        // including the poisoned destination before a device write.
        OK(vkFlushMappedMemoryRanges(t.dev,1,&range));
        auto begin=info<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        OK(vkBeginCommandBuffer(cmd,&begin));
        auto barrier=info<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
        barrier.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,
                             1,&barrier,0,nullptr,0,nullptr);
        VkBufferCopy copy{0,0,bytes};
        vkCmdCopyBuffer(cmd,t.buffer[src],t.buffer[dst],1,&copy);
        barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,
                             1,&barrier,0,nullptr,0,nullptr);
        OK(vkEndCommandBuffer(cmd));
        MUST(mapped() && stage_checkpoint(step,0));
        OK(vkQueueSubmit(queue,1,&sub,t.fence));
        const auto waited=vkWaitForFences(t.dev,1,&t.fence,VK_TRUE,3000000000ULL);
        if(waited!=VK_SUCCESS){
            std::fprintf(stderr,"HOST_FENCE_HOLD step=%u result=%d\n",step,int(waited));
            std::_Exit(3); // No userspace teardown of potentially in-flight resources.
        }
        MUST(mapped() && stage_checkpoint(step,1));
        if(dst==0) { OK(vkInvalidateMappedMemoryRanges(t.dev,1,&range)); }
        std::memcpy(actual.data(),t.map[dst],bytes);
        MUST(write(t.fd,actual.data(),bytes)==ssize_t(bytes));
        MUST(mapped() && stage_checkpoint(step,2));
        for(unsigned j=0;j<words;j++) if(actual[j]!=expected[j]){
            std::fprintf(stderr,"HOST_MISMATCH step=%u index=%u got=%08x expected=%08x\n",
                         step,j,actual[j],expected[j]);
            return 5;
        }
        std::printf("HOST_COPY step=%u source=%s words=%u fence=ok\n",step,src?"coherent":"import",words);
    }
    const int fd=t.fd;
    t.fd=-1;
    MUST(!close(fd));
    return 0;
}

int main(int argc,char**) {
    setvbuf(stdout,nullptr,_IOLBF,0);
    struct stat r{};
    if(argc!=1 || lstat("/dev/dri/renderD128",&r) || !S_ISCHR(r.st_mode) ||
       r.st_rdev!=makedev(226,128) || !geteuid() || getuid()!=geteuid()) return 64;
    MUST(getenv("VK_DRIVER_FILES") && !strcmp(getenv("VK_DRIVER_FILES"),manifest));
    for(auto var:{"VKT_GPU","VK_ICD_FILENAMES","VK_ADD_DRIVER_FILES","VK_INSTANCE_LAYERS",
                  "VK_LAYER_PATH","VK_DEVICE_SELECT","MESA_VK_DEVICE_SELECT","MESA_EXTENSION_OVERRIDE",
                  "LD_PRELOAD","LD_AUDIT","MESA_VK_VERSION_OVERRIDE","V3D_DEBUG","V3DV_DEBUG",
                  "V3DV_VIDEO","V3DV_RT","V3DV_DESCRIPTOR_INDEXING","VK_LOADER_LAYERS_ENABLE"})
        MUST(!getenv(var));
    MUST(stage40::verify());
    alarm(45);
    Trial t;
    auto app=info<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.pApplicationName="command-host-roundtrip";
    app.apiVersion=VK_API_VERSION_1_3;
    auto ci=info<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    ci.pApplicationInfo=&app;
    OK(vkCreateInstance(&ci,nullptr,&t.instance));
    uint32_t n=1;
    VkPhysicalDevice pd{};
    OK(vkEnumeratePhysicalDevices(t.instance,&n,&pd));
    MUST(n==1 && pd && mapped());
    n=0;
    OK(vkEnumerateDeviceExtensionProperties(pd,nullptr,&n,nullptr));
    MUST(n && n<1024);
    std::vector<VkExtensionProperties> list(n);
    OK(vkEnumerateDeviceExtensionProperties(pd,nullptr,&n,list.data()));
    MUST(list.size()==n);
    const char *ext=VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME;
    unsigned advertised=0,has_drm=0;
    for(const auto &e:list){
        if(!strcmp(e.extensionName,ext)){
            MUST(e.specVersion==VK_EXT_EXTERNAL_MEMORY_HOST_SPEC_VERSION);
            ++advertised;
        }
        if(!strcmp(e.extensionName,VK_EXT_PHYSICAL_DEVICE_DRM_EXTENSION_NAME)) ++has_drm;
    }
    MUST(advertised==1 && has_drm==1);
    auto p=info<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
    auto id=info<VkPhysicalDeviceDriverProperties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES);
    auto host=info<VkPhysicalDeviceExternalMemoryHostPropertiesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT);
    auto drm=info<VkPhysicalDeviceDrmPropertiesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRM_PROPERTIES_EXT);
    p.pNext=&id; id.pNext=&host; host.pNext=&drm;
    vkGetPhysicalDeviceProperties2(pd,&p);
    const auto &x=p.properties;
    MUST(id.driverID==VK_DRIVER_ID_MESA_V3DV && x.vendorID==0x14e4 &&
         x.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU && !strcmp(x.deviceName,"V3D 7.1.10.2") &&
         x.apiVersion>=VK_API_VERSION_1_3 && drm.hasRender && drm.renderMajor==226 && drm.renderMinor==128);
    const long page=sysconf(_SC_PAGESIZE);
    MUST(page>=4096 && page<=65536 && !(page&(page-1)) && host.minImportedHostPointerAlignment==VkDeviceSize(page));
    MUST(external_ok(pd,false) && external_ok(pd,true));
    VkPhysicalDeviceMemoryProperties m{};
    vkGetPhysicalDeviceMemoryProperties(pd,&m);
    MUST(m.memoryTypeCount>=3 && m.memoryTypes[2].propertyFlags==
        (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT) &&
        m.memoryTypes[0].propertyFlags==(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT|
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT));
    std::printf("DEVICE name=%s api=%u.%u.%u driver=%u page=%ld\n",x.deviceName,VK_VERSION_MAJOR(x.apiVersion),
                VK_VERSION_MINOR(x.apiVersion),VK_VERSION_PATCH(x.apiVersion),x.driverVersion,page);
    auto features=info<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    auto m4=info<VkPhysicalDeviceMaintenance4Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_FEATURES);
    features.pNext=&m4;
    vkGetPhysicalDeviceFeatures2(pd,&features);
    MUST(m4.maintenance4==VK_TRUE);
    n=0;
    vkGetPhysicalDeviceQueueFamilyProperties(pd,&n,nullptr);
    MUST(n && n<32);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(pd,&n,families.data());
    MUST(n==families.size());
    uint32_t family=0;
    while(family<n && !(families[family].queueFlags&VK_QUEUE_GRAPHICS_BIT)) ++family;
    MUST(family<n && families[family].queueCount);
    float priority=0.5f;
    auto queue=info<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    queue.queueCount=1; queue.queueFamilyIndex=family; queue.pQueuePriorities=&priority;
    auto dc=info<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    dc.queueCreateInfoCount=1; dc.pQueueCreateInfos=&queue;
    dc.enabledExtensionCount=1; dc.ppEnabledExtensionNames=&ext; dc.pNext=&m4;
    MUST(bind_physical());
    OK(vkCreateDevice(pd,&dc,nullptr,&t.dev));
    MUST(bind_logical() && mapped());
    std::puts("CLEAR_READY");
    MUST(!sleep(2) && mapped());
    if(int result=allocate(t,page)) return result;
    if(int result=transfer(t,family)) return result;
    std::puts("CLEAR_OBSERVE");
    MUST(!sleep(2) && mapped() && stage_checkpoint(10,3));
    t.close_resources();
    std::puts("HOST_PASS pairs=5 copies=10 words=163840 resets=31");
    return std::fflush(stdout) || std::fflush(stderr) ? 6 : 0;
}
