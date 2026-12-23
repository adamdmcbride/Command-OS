// SPDX-License-Identifier: MIT
#include "profile.hpp"
#include <cstdio>
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"PROFILE_ERROR %d\n",__LINE__);return 1; } } while(0)
int main(){
   using namespace transfer_profile;
   unsigned rejected=0;
   for(unsigned i=0;i<2;++i) {
      const VkMemoryRequirements exact={65792,256,i==0 ? 4u:5u};
      CHECK(requirements(i,exact));
      for(unsigned bit=0;bit<64;++bit) {
         auto changed=exact;
         changed.size^=VkDeviceSize(1)<<bit;
         CHECK(!requirements(i,changed));
         changed=exact;
         changed.alignment^=VkDeviceSize(1)<<bit;
         CHECK(!requirements(i,changed));
         rejected+=2;
         if(bit<32) {
            changed=exact;
            changed.memoryTypeBits^=1u<<bit;
            CHECK(!requirements(i,changed));
            ++rejected;
         }
      }
      CHECK(!requirements(2,exact));
      ++rejected;
   }
   CHECK(!requirements(0,{65536,256,4}));
   CHECK(!requirements(0,{65792,256,5}));
   CHECK(imported(4096,4096,4,69632));
   CHECK(!imported(16384,16384,4,81920));
   CHECK(!imported(-1,4096,4,69632));
   CHECK(!imported(4096,65536,4,69632));
   CHECK(!imported(4096,4096,5,69632));
   CHECK(!imported(4096,4096,4,65792));
   rejected+=7;
   CHECK(rejected==329);
   std::printf("PROFILE_OK positives=3 rejected=%u\n",rejected);
}
