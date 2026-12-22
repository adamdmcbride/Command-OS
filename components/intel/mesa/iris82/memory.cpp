// SPDX-License-Identifier: MIT
#include "anv_hsw_paged.hpp"
#include "anv_hsw_windows.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
using namespace hsw;
int main(int argc,char **argv) {
   constexpr uint64_t G=1ull<<30;
   int dir=-1;
   if (argc==2) {dir=open(argv[1],O_DIRECTORY|O_RDONLY|O_NOFOLLOW);assert(dir>=0);}
   for (uint64_t size:{4*G,16*G,32*G}) {
      Paged p;
      assert(!p.open(size,3,128*Paged::page,dir));
      auto x=p.buffer();
      std::mt19937 rng(20261220);
      std::array<uint64_t,48> positions{}, reference{};
      for (unsigned i=0;i<positions.size();i++) {
         positions[i]=(uint64_t(rng())%(size/Paged::page-1))*Paged::page+Paged::page-3;
         if (i==0) positions[i]=0;
         if (i==1) positions[i]=size-8;
         if (i==2 && size>4*G) positions[i]=4*G-3;
         if (i==3 && size>4*G) positions[i]=4*G;
         if (i==4 && size>16*G) positions[i]=16*G+16;
         // No overlapping records in the randomized oracle.
         if (i==3 && size>4*G) positions[i]+=8;
         for (unsigned j=0;j<i;j++) assert(positions[i]+8<=positions[j] || positions[j]+8<=positions[i]);
      }
      for (unsigned i=0;i<4096;i++) {
         const auto k=rng()%positions.size();
         if (rng()&1) {
            reference[k]=(uint64_t(rng())<<32)|rng();
            assert(x.put(positions[k],&reference[k],8));
         } else {
            uint64_t value=~0ull;
            assert(x.get(positions[k],&value,8) && value==reference[k]);
         }
         if (i%257==0) assert(!p.flush());
      }
      assert(!p.flush() && p.evicted() && p.restored());
      for (unsigned k=0;k<positions.size();k++) {
         uint64_t value=0;
         assert(x.get(positions[k],&value,8) && value==reference[k]);
      }
      assert(!x.get(UINT64_MAX-2,&reference,8) && !x.put(size-1,&reference,8));
      std::printf("PASS host abi=%zu GiB=%llu operations=4096 evictions=%llu reloads=%llu\n",
            sizeof(void*)*8,(unsigned long long)(size/G),(unsigned long long)p.evicted(),
            (unsigned long long)p.restored());
   }
   Paged src,dst;
   assert(!src.open(32*G,1,Paged::page,dir) && !dst.open(16*G,2,Paged::page,dir));
   uint64_t value=1;
   assert(!src.buffer().put(Paged::page-1,&value,8));
   assert(src.buffer().put(0,&value,8) && !src.buffer().put(4*G,&value,8));
   assert(!src.flush() && src.buffer().get(0,&value,8) && value==1);
   Windows w;
   auto plan=[&](uint64_t n, size_t bytes, uint64_t offset, Logical output) {
      return w.plan(src.buffer(),output,offset,4*G,n,1024,16,4,G,bytes,4096);
   };
   assert(!plan(G,4096,0,dst.buffer()) && !plan(G,160<<20,31*G,dst.buffer()));
   assert(!plan(G,160<<20,0,src.buffer()) && !plan(G,160<<20,3,dst.buffer()));
   assert(!plan(UINT64_MAX,160<<20,0,dst.buffer()));
   for (auto n:std::array<uint64_t,4>{G,G-37,1,1025}) {
      assert(plan(n,160<<20,8*G,dst.buffer()));
      Window s{};
      uint64_t seen=0;
      while (w.slice(seen,s)) {
         assert(s.source==8*G+16*seen && s.dest==4*G+4*seen && s.first==seen);
         assert(s.read==s.count*16 && s.write==s.count*4 && s.read+s.write<=160u<<20);
         seen+=s.count;
      }
      assert(seen==n && !w.slice(1,s));
   }
   if (dir>=0) close(dir);
   puts("PASS quota overflow alias alignment tails");
}
