#include <cstdio>
#include <cerrno>
#include <unistd.h>
#include <vulkan/vulkan.h>
int main() {
    if (!access("/dev/dri", F_OK) || errno != ENOENT) return 1;
    VkApplicationInfo app{};
    app.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo info{};
    info.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo=&app;
    VkInstance instance;
    if(vkCreateInstance(&info,nullptr,&instance)) return 2;
    uint32_t count=1;
    VkPhysicalDevice device{};
    if(vkEnumeratePhysicalDevices(instance,&count,&device)||count!=1)return 3;
    VkPhysicalDeviceProperties p{};
    vkGetPhysicalDeviceProperties(device,&p);
    std::printf("%s %x ",p.deviceName,p.deviceID);
    for(auto c:p.pipelineCacheUUID)std::printf("%02x",c);
    std::puts("");
    vkDestroyInstance(instance,nullptr);
}
