#include <hsw_packing.h>
#include <cstdint>
#include <cstdio>
#include <climits>
#include <cassert>

int main(){
    constexpr uint64_t mb=1048576;
    unsigned checks=0;
    for(int heap=1;heap<=2048;++heap){
        uint64_t bytes=heap*mb+4096;
        for(long m=-2;m<=2050;++m){
            uint64_t result=hsw_heap_limit(bytes,m);
            assert(result<=bytes);
            if(m<64 || m>heap)assert(result==bytes);
            else assert(result==m*mb);
            ++checks;
        }
        assert(hsw_heap_limit(bytes,LONG_MAX)==bytes);
        assert(hsw_heap_limit(bytes,LONG_MIN)==bytes);
        checks+=2;
    }
    std::printf("heap checks=%u max_long=%ld\n",checks,LONG_MAX);
}
