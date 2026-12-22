// SPDX-License-Identifier: MIT
#include "anv_hsw_grid.hpp"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"grid:%d\n",__LINE__); std::abort(); } } while (false)

struct Slots {
    size_t spans[2]{};
    int failedPin = -1, failedRelease = -1;
    size_t used() const { return spans[0]+spans[1]; }
    int pin(int i, uint64_t, size_t bytes) {
        if (i==failedPin || spans[i]) return 1;
        spans[i]=bytes;
        return 0;
    }
    int evict(int i) {
        if (!spans[i] || i==failedRelease) return 1;
        spans[i]=0;
        return 0;
    }
};
int main() {
    constexpr hsw::Grid g{1ull<<30,1024,1u<<24,16,4};
    constexpr size_t budget = 320u<<20, limit = 1u<<30;
    uint64_t next=0;
    auto done=[](const auto&){ return true; };
    Slots p;
    CHECK(hsw::run_grid(p,g,budget,limit,4096,0,g.items,[&](const hsw::Grid::Slice &s){
        CHECK(s.first==next && s.first%g.lanes==0);
        CHECK(s.inputOffset==next*16 && s.outputOffset==next*4);
        CHECK(s.inputBytes==(256u<<20) && s.outputBytes==(64u<<20));
        CHECK(p.used()==budget);
        next+=g.width;
        return true;
    },done));
    CHECK(!p.used() && next==g.items);
    CHECK(!g.valid(budget-1,limit,4096) && !g.valid(budget,(256u<<20)-1,4096));
    CHECK(!g.valid(budget,limit,0) && !g.valid(budget,limit,8193));
    for (auto bad : {hsw::Grid{1,1,0,4,4}, hsw::Grid{1024,0,1024,4,4},
                     hsw::Grid{1024,3,1024,4,4},hsw::Grid{1025,1,1024,4,4},
                     hsw::Grid{1ull<<60,1,1024,16,4},hsw::Grid{1ull<<60,1,1024,4,16}})
        CHECK(!bad.valid(budget,limit,4096));
    int calls=0;
    auto count=[&](const auto&){ ++calls;return true; };
    CHECK(!g.walk(budget,limit,4096,1,g.items,count));
    CHECK(!g.walk(budget,limit,4096,0,g.items+g.width,count));
    p.failedPin=1;
    CHECK(!hsw::run_grid(p,g,budget,limit,4096,0,g.items,count,done));
    CHECK(!p.used() && !calls);
    p.failedPin=-1;p.failedRelease=1;
    CHECK(!hsw::run_grid(p,g,budget,limit,4096,0,g.items,count,done));
    CHECK(p.used()==budget && calls==1);
    CHECK(!hsw::run_grid(p,g,budget,limit,4096,0,g.items,count,done) && calls==1);
    p={};
    CHECK(!hsw::run_grid(p,g,budget,limit,4096,0,g.items,[&](const auto&){++calls;return false;},done));
    CHECK(p.used()==budget && calls==2);
    std::printf("PASS grid abi=%zu items=%llu segments=64 negative=ok\n",sizeof(void*)*8,
                static_cast<unsigned long long>(next));
}
