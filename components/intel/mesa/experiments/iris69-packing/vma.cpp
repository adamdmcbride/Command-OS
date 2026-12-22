#include "util/vma.h"
#include "hsw_packing.h"
#include <cassert>
#include <array>
#include <cstdio>
#include <random>

constexpr uint64_t page=4096, guard=65536, capacity=32<<20;
struct Slot {uint64_t pos,size;};
int main(){
 for(bool mode:{false,true}){
   hsw_packing p{};p.enabled=mode;
   for(bool image:{false,true}) for(bool replay:{false,true})
     for(unsigned i=0;i<=131072;i++){
       bool eligible=mode&&!image&&!replay&&i&&i<guard&&i%page==0;
       assert(hsw_alignment(&p,i,image,replay)==(eligible?page:guard));
     }
   std::array<Slot,768> slots{};
   std::array<bool,capacity/page> used{};
   util_vma_heap heap{};
   util_vma_heap_init(&heap,2*guard,capacity-guard);
   heap.alloc_high=false;
   std::mt19937 random(5100);
   uint64_t live=0;
   unsigned placed=0, misses=0;
   auto erase=[&](Slot &s){
      if(!s.pos)return;
      for(uint64_t i=0;i<s.size;i+=page){
         auto &x=used[(s.pos-guard+i)/page];assert(x);x=false;
      }
      live-=s.size;
      util_vma_heap_free(&heap,s.pos,s.size);s={};
   };
   for(unsigned i=0;i<40000;i++){
      auto &s=slots[random()%slots.size()];
      erase(s);
      uint64_t size=(1+random()%20)*page;
      bool replay=(random()%23)==0;
      auto alignment=hsw_alignment(&p,size,(random()%13)==0,replay);
      uint64_t pos=0;
      if(replay){
         auto fixed=(2+random()%508)*guard;
         if(util_vma_heap_alloc_addr(&heap,fixed,size))pos=fixed;
      } else pos=util_vma_heap_alloc(&heap,size,alignment);
      if(pos){
        assert(pos>=2*guard && pos%alignment==0 && pos-guard+size<=capacity);
        for(uint64_t j=0;j<size;j+=page){
           auto &x=used[(pos-guard+j)/page];assert(!x);x=true;
        }
        live+=size; s={pos,size};++placed;
        hsw_record(&p,capacity,heap.free_size,pos,size,alignment);
      } else ++misses;
      assert(live+heap.free_size==capacity-guard);
   }
   for(auto &s:slots)erase(s);
   assert(!live && heap.free_size==capacity-guard);
   assert(util_vma_heap_get_max_free_continuous_size(&heap)==capacity-guard);
   util_vma_heap_finish(&heap);
   std::printf("pack=%d accepted=%u unavailable=%u packed=%u peak_live=%llu verified=40000\n",
               int(mode),placed,misses,p.packed,(unsigned long long)p.peak_live);
 }
}
