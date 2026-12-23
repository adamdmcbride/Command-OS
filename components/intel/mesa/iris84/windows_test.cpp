// SPDX-License-Identifier: MIT
#include "windows.hpp"
#include <cstdio>
#include <cassert>
#include <initializer_list>
int main() {
    using namespace iris84;
    constexpr Size rays = 1ull << 30;
    for (Size stride : {Size{16}, Size{4}}) {
        Size pos=0, bytes=0, calls=0;
        auto visit = [&](Size start, size_t n, Size first, size_t items) {
            assert(pos==first && start==bytes && n==items*stride && n<=span && items);
            pos += items; bytes += n; ++calls;
            return true;
        };
        assert(windows(rays*stride,0,rays,stride,visit));
        assert(pos==rays && bytes==rays*stride && calls==bytes/span);
        assert(!windows(bytes-1,0,rays,stride,visit));
        assert(!windows(UINT64_MAX,UINT64_MAX-1,1,stride,visit));
        assert(!windows(UINT64_MAX,0,UINT64_MAX,stride,visit));
        assert(!windows(bytes,0,rays,0,visit));
        assert(!windows(bytes,0,0,stride,visit));
    }
    Size i=0;
    assert(!windows(3*span,0,3*span,1,[&](auto...){return ++i<2;}));
    assert(i==2);
    assert(windows((1ull<<34)+12,1ull<<34,3,4,[](Size off,size_t n,Size first,size_t items){
        return off==(1ull<<34)&& n==12 && first==0 && items==3;
    }));
    size_t tail=0;
    assert(windows(UINT64_MAX,UINT64_MAX-span-37,span+37,1,
        [&](Size,size_t n,Size,size_t){tail=n;return true;}));
    assert(tail==37);
    std::printf("PASS windows abi=%zu input=17179869184 output=4294967296 peak=16777216 tail=37\n",sizeof(void*)*8);
}
