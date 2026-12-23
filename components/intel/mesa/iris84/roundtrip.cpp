// SPDX-License-Identifier: MIT
// Full host-only offset and byte preservation test. No shader or GPU emulation.
#include "windows.hpp"
#include "blocks.hpp"
#include <cstdio>
#include <cstdlib>
using U = std::uint32_t;
#include "origins.hpp"

namespace {
constexpr iris84::Size count=1ull<<30;
template<class T, class Generate>
bool transfer(compressed::Store& store, unsigned file, bool write, Generate generate){
    using iris84::Size;
    std::vector<T> data(iris84::span/sizeof(T));
    return iris84::windows(count*sizeof(T),0,count,sizeof(T),
        [&](Size offset,size_t bytes,Size first,size_t elements){
          if(write) {
            for(size_t i=0;i<elements;i++)data[i]=generate(U(first+i));
          }
          if(store.transfer(file,offset,data.data(),bytes,write)!=0)return false;
          if(!write) {
            for(size_t i=0;i<elements;i++){
              const T expected=generate(U(first+i));
              if(std::memcmp(&expected,&data[i],sizeof(T)))return false;
            }
          }
          if((offset+bytes)%(1ull<<30)==0) {
             std::printf("file=%u write=%d GiB=%u\n",file,int(write),unsigned((offset+bytes)>>30));
             std::fflush(stdout);
          }
          return true;
        });
}
}
int main(){
    compressed::Store store(768ull<<20);
    // Use a varying per-index pattern so even a full 4 GiB wrap is observable.
    auto pattern=[](U i){return (i^(i>>12))&0x3ffu;};
    for(bool write : {true,false}){
        if(!transfer<Origin>(store,8,write,origin) ||
           !transfer<U>(store,9,write,pattern))return 1;
    }
    if(store.written!=20ull<<30 || store.read!=store.written || !store.evicted || !store.restored)return 2;
    std::printf("PASS host abi=%zu records=1073741824 bytes_each_way=21474836480 peak_encoded=%llu\n",
        sizeof(void*)*8,static_cast<unsigned long long>(store.peak));
}
