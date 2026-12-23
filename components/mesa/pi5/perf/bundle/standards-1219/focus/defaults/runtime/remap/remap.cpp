// SPDX-License-Identifier: MIT
// Exercise the private V3DV entry points with in-memory, post-allocation BOs.
// No kernel import, DRM file, Vulkan instance or queue is involved.
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <sys/mman.h>
#include <unistd.h>
extern "C" {
#include "v3dv_bo.h"
}
#include "v3dv_device.h"
#include "v3dv_entrypoints.h"

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"MISMATCH line=%d\n",__LINE__); return 1; } } while (0)
enum class Kind { User, HostOnly, Cached, Ordinary };
struct Slice { uint32_t offset, size; };
static constexpr Slice slices[] = {
   {0,65536}, {4096,4096}, {65536,4096}, {0,0}, {256,256}, {32768,0}
};
static int check_mapping(v3dv_device &device, Kind kind, bool fixed, unsigned lane,
                         unsigned &maps, unsigned &lost) {
   constexpr unsigned extent=69632;
   auto *pages=static_cast<uint8_t *>(mmap(nullptr,extent,PROT_READ|PROT_WRITE,
                                          MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
   CHECK(pages!=MAP_FAILED);
   std::memset(pages,0x5a,extent);
   v3dv_bo bo{};
   bo.size=bo.map_size=extent;
   bo.map=pages;
   bo.is_userptr=kind==Kind::User;
   bo.is_import=bo.is_userptr;
   bo.host_only=kind==Kind::HostOnly;
   v3dv_device_memory mem{};
   mem.bo=&bo;
   mem.cached_dmabuf_fd=-1;
   // The keep-map predicate checks presence only. No file is created.
   mem.cached_memfd=kind==Kind::Cached ? 12345 : -1;
   const auto dev=v3dv_device_to_handle(&device);
   VkMemoryMapInfoKHR info{};
   info.sType=VK_STRUCTURE_TYPE_MEMORY_MAP_INFO_KHR;
   info.memory=v3dv_device_memory_to_handle(&mem);
   VkMemoryUnmapInfoKHR end{};
   end.sType=VK_STRUCTURE_TYPE_MEMORY_UNMAP_INFO_KHR;
   end.memory=info.memory;
   const unsigned n=sizeof(slices)/sizeof(*slices);
   const unsigned count=kind==Kind::Ordinary || (kind==Kind::User && !fixed) ? 1 : n;
   for(unsigned i=0;i<count;++i) {
      const auto &slice=slices[(i+lane)%n];
      info.offset=slice.offset;
      info.size=slice.size ? slice.size : VK_WHOLE_SIZE;
      void *p=nullptr;
      CHECK(v3dv_MapMemory2KHR(dev,&info,&p)==VK_SUCCESS);
      CHECK(p==pages+slice.offset);
      const unsigned last=slice.size ? slice.offset+slice.size-1 : extent-1;
      CHECK(static_cast<uint8_t*>(p)[last-slice.offset]==pages[last]);
      const auto marker=static_cast<uint8_t>(0xa0+i+lane);
      static_cast<uint8_t*>(p)[last-slice.offset]=marker;
      ++maps;
      CHECK(v3dv_UnmapMemory2KHR(dev,&end)==VK_SUCCESS);
      if(kind==Kind::Ordinary) {
         CHECK(!bo.map && !bo.map_size);
         return 0;
      }
      CHECK(pages[last]==marker);
      if(kind==Kind::User && !fixed) {
         CHECK(bo.is_userptr && !bo.map && !bo.map_size);
         ++lost;
      } else {
         CHECK(bo.map==pages && bo.map_size==extent);
      }
   }
   if (kind==Kind::User && fixed) {
      // Final BO cleanup still drops driver bookkeeping, never app pages.
      v3dv_bo_unmap(&device,&bo);
      CHECK(!bo.map && !bo.map_size);
      pages[0]=0xab;
      CHECK(pages[0]==0xab);
   }
   CHECK(munmap(pages,extent)==0);
   return 0;
}
int main(int argc,char **argv) {
   CHECK(argc==2 && (!strcmp(argv[1],"base") || !strcmp(argv[1],"fixed")));
   CHECK(access("/dev/dri",F_OK)!=0 && sysconf(_SC_PAGESIZE)==4096);
   const bool fixed=!strcmp(argv[1],"fixed");
   static v3dv_device device{};
   device.fd=-1;
   const Kind kinds[]={Kind::User,Kind::HostOnly,Kind::Cached,Kind::Ordinary};
   unsigned maps[4]{}, lost=0;
   for(unsigned lane=0;lane<6;++lane)
      for(unsigned i=0;i<4;++i)
         CHECK(check_mapping(device,kinds[i],fixed,lane,maps[i],lost)==0);
   CHECK(maps[0]==(fixed?36u:6u) && lost==(fixed?0u:6u));
   CHECK(maps[1]==36 && maps[2]==36 && maps[3]==6);
   std::printf("REMAP %s user=%u lost=%u host_only=%u cached=%u ordinary=%u imports=0 submits=0\n",
               argv[1],maps[0],lost,maps[1],maps[2],maps[3]);
}
