// SPDX-License-Identifier: MIT
// Link directly to the same Mesa objects as the private ICD. No device is opened.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
extern "C" {
#include "v3dv_bo.h"
}
#include "v3dv_device.h"
#include "v3dv_entrypoints.h"
#include <initializer_list>
#define VERIFY(x) do { if (!(x)) { std::fprintf(stderr, "MASK_REFUSED line=%d\n",__LINE__); return 1; } } while (0)
template<class T> T make(VkStructureType s) { T x{}; x.sType=s; return x; }
int main(int argc, char **argv) {
   VERIFY(argc==2 && (!strcmp(argv[1],"base") || !strcmp(argv[1],"fixed")));
   const bool fixed=!strcmp(argv[1],"fixed");
   // Stack-independent data fixtures. No real device, import or kernel response.
   static v3dv_physical_device physical{};
   static v3dv_device logical{};
   logical.pdevice=&physical;
   logical.fd=-1;
   physical.render_fd=-1;
   physical.memory.memoryTypeCount=3;
   physical.memory.memoryTypes[2].propertyFlags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
   const auto dev=v3dv_device_to_handle(&logical);
   const auto pd=v3dv_physical_device_to_handle(&physical);
   const auto host=VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
   const auto dma=VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
   const auto opaque=VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
   auto external=make<VkExternalMemoryBufferCreateInfo>(VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO);
   auto shape=make<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
   auto request=make<VkDeviceBufferMemoryRequirements>(VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS);
   request.pCreateInfo=&shape;
   const long page=sysconf(_SC_PAGESIZE);
   VERIFY(page>0 && page<=65536);
   alignas(65536) static unsigned char aligned[65536];
   auto pointer=make<VkMemoryHostPointerPropertiesEXT>(VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT);
   unsigned tests=0, matches=0, disjoint=0;
   for (bool present : {false,true}) {
      physical.has_userptr=present;
      if (present) {
         VERIFY(v3dv_GetMemoryHostPointerPropertiesEXT(dev,host,aligned,&pointer)==VK_SUCCESS);
         VERIFY(pointer.memoryTypeBits==4);
      }
      for (unsigned usage=1;usage<512;usage++) {
         const bool indirect=usage & VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
         shape.usage=usage;
         auto q=make<VkPhysicalDeviceExternalBufferInfo>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO);
         q.handleType=host;
         q.usage=usage;
         auto answer=make<VkExternalBufferProperties>(VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES);
         v3dv_GetPhysicalDeviceExternalBufferProperties(pd,&q,&answer);
         auto features=answer.externalMemoryProperties.externalMemoryFeatures;
         VERIFY(features==(present && (!fixed || !indirect) ? unsigned(VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) : 0u));
         for (unsigned kind : {0u,unsigned(host),unsigned(dma),unsigned(opaque)}) {
            external.handleTypes=kind;
            shape.pNext=kind?&external:nullptr;
            for (unsigned size : {1u,4096u,65536u,65537u}) {
               shape.size=size;
               auto result=make<VkMemoryRequirements2>(VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2);
               v3dv_GetDeviceBufferMemoryRequirements(dev,&request,&result);
               auto r=result.memoryRequirements;
               VERIFY(r.alignment && (r.size%r.alignment)==0 && r.size>=size+64);
               const unsigned want=kind==0 ? (indirect?1:5) :
                    (fixed && present && kind==host && !indirect ? 4:1);
               VERIFY(r.memoryTypeBits==want);
               if (kind==host && present && !indirect) {
                  if (pointer.memoryTypeBits & r.memoryTypeBits) matches++; else disjoint++;
                  if (usage==3 && size==65536)
                     std::printf("TRANSFER mask=%x pointer=%x padded=%llu\n",r.memoryTypeBits,
                        pointer.memoryTypeBits,(unsigned long long)r.size);
               }
               tests++;
            }
         }
      }
   }
   VERIFY(tests==16352 && matches==(fixed?1020u:0u) && disjoint==(fixed?0u:1020u));
   std::printf("MASK_OK mode=%s rows=%u matched=%u disjoint=%u imports=0 submits=0\n",
               argv[1],tests,matches,disjoint);
}
