// SPDX-License-Identifier: MIT
// M5 no-device V3DV test. Only the test executable links the USERPTR stub.
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cerrno>
#include <cstdint>
#include <unistd.h>
#include <initializer_list>
extern "C" {
#include "v3dv_bo.h"
}
#include "v3dv_device.h"
#include "v3dv_userptr.h"
#include "v3dv_entrypoints.h"
#include "util/cache_ops.h"
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"MISMATCH line=%d\n",__LINE__); return 1; } } while (0)
static constexpr unsigned extent=69632;
struct Request {
   void *ptr;
   uint32_t handle, offset;
   unsigned calls, unexpected;
   bool reject;
};
static Request expected{};
extern "C" int __wrap_drmIoctl(int fd, unsigned long request, void *arg) {
   ++expected.calls;
   if (fd==-1 && request==DRM_IOCTL_V3D_USERPTR && arg) {
      auto &u=*static_cast<drm_v3d_userptr*>(arg);
      if (u.user_ptr==reinterpret_cast<uintptr_t>(expected.ptr) && u.user_size==extent &&
          !u.flags && !u.pad && !u.handle && !u.offset) {
         if(expected.reject) { errno=ENOMEM; return -1; }
         u.handle=expected.handle;
         u.offset=expected.offset;
         return 0;
      }
   }
   ++expected.unexpected;
   errno=EINVAL;
   return -1;
}
int main(int argc,char **argv) {
   CHECK(argc==2 && (!strcmp(argv[1],"base") || !strcmp(argv[1],"fixed")));
   CHECK(access("/dev/dri",F_OK)==-1 && errno==ENOENT && sysconf(_SC_PAGESIZE)==4096);
   const bool fixed=!strcmp(argv[1],"fixed");
   static v3dv_device device{};
   device.fd=-1;
   util_sparse_array_init(&device.bo_map,sizeof(v3dv_bo),512);
   const auto dev=v3dv_device_to_handle(&device);
   unsigned failures=0, lost=0, rounds=0, syncs=0;
   const bool can_sync=util_has_cache_ops();
   for (unsigned lane=0;lane<8;++lane) {
      void *storage=nullptr;
      CHECK(!posix_memalign(&storage,4096,extent));
      auto *bytes=static_cast<uint8_t*>(storage);
      std::memset(bytes,0x5a,extent);
      v3dv_device_memory mem{};
      mem.cached_dmabuf_fd=mem.cached_memfd=-1;
      VkImportMemoryHostPointerInfoEXT imp{};
      imp.sType=VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT;
      imp.handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
      imp.pHostPointer=storage;
      expected={storage,lane+1,0x40000u*(lane+1),0,0,false};
      for (unsigned bad=0;bad<7;++bad) {
         auto copy=imp;
         if (bad==0) copy.pHostPointer=nullptr;
         if (bad==1) copy.pHostPointer=bytes+1;
         if (bad==2) copy.handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_MAPPED_FOREIGN_MEMORY_BIT_EXT;
         expected.reject=(bad==6);
         const VkDeviceSize count=bad==3?0:bad==4?extent-1:extent;
         CHECK(v3dv_userptr_import(&device,&mem,bad==5?0:2,&copy,count)==VK_ERROR_INVALID_EXTERNAL_HANDLE);
         CHECK(!mem.bo && expected.calls==(bad==6?1u:0u) && !expected.unexpected);
         ++failures;
      }
      expected.reject=false;
      CHECK(v3dv_userptr_import(&device,&mem,2,&imp,extent)==VK_SUCCESS);
      CHECK(mem.bo && mem.bo==v3dv_device_lookup_bo(&device,expected.handle));
      auto &bo=*mem.bo;
      CHECK(bo.is_import && bo.is_userptr && bo.handle==expected.handle && bo.offset==expected.offset);
      CHECK(bo.map==storage && bo.map_size==extent && bo.size==extent);
      VkMemoryMapInfoKHR info{};
      info.sType=VK_STRUCTURE_TYPE_MEMORY_MAP_INFO_KHR;
      info.memory=v3dv_device_memory_to_handle(&mem);
      VkMemoryUnmapInfoKHR end{};
      end.sType=VK_STRUCTURE_TYPE_MEMORY_UNMAP_INFO_KHR;
      end.memory=info.memory;
      for (unsigned i=0;i<12;++i) {
         info.offset=((i*5+lane)%17)*4096;
         info.size=i%2?VK_WHOLE_SIZE:4096;
         void *p=nullptr;
         CHECK(v3dv_MapMemory2KHR(dev,&info,&p)==VK_SUCCESS && p==bytes+info.offset);
         CHECK(*static_cast<uint8_t*>(p)==0x5a);
         *static_cast<uint8_t*>(p)=static_cast<uint8_t>(lane*12+i+1);
         if(can_sync) {
            VkMappedMemoryRange range{};
            range.sType=VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
            range.memory=info.memory;
            range.offset=info.offset;
            range.size=info.size;
            CHECK(v3dv_FlushMappedMemoryRanges(dev,1,&range)==VK_SUCCESS);
            CHECK(v3dv_InvalidateMappedMemoryRanges(dev,1,&range)==VK_SUCCESS);
            ++syncs;
         }
         CHECK(v3dv_UnmapMemory2KHR(dev,&end)==VK_SUCCESS);
         CHECK(bytes[info.offset]==lane*12+i+1);
         ++rounds;
         if(!fixed) {
            CHECK(!bo.map && !bo.map_size);
            ++lost;
            break;
         }
         CHECK(bo.map==storage && bo.map_size==extent);
      }
      if(fixed) v3dv_bo_unmap(&device,&bo);
      CHECK(!bo.map && !bo.map_size && expected.calls==2 && !expected.unexpected);
      for(unsigned j=0;j<extent;++j) {
         unsigned want=0x5a;
         for(unsigned i=0;i<(fixed?12u:1u);++i)
            if (j==((i*5+lane)%17)*4096) want=lane*12+i+1;
         CHECK(bytes[j]==want);
      }
      std::free(storage);
   }
   util_sparse_array_finish(&device.bo_map);
   CHECK(failures==56 && lost==(fixed?0u:8u) && rounds==(fixed?96u:8u));
   CHECK(syncs==(can_sync?rounds:0u));
   std::printf("IMPORT_MODEL %s accepted=8 refused=%u mappings=%u lost=%u cache_pairs=%u bytes=557056 real_imports=0 submits=0\n",
               argv[1],failures,rounds,lost,syncs);
}
