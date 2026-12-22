// SPDX-License-Identifier: MIT
// Exercise the shipping helper directly. Each dispatch of ready work
// releases the next dependency, with no extra thread or GPU necessary.
#include "hsw_host.cpp"
#include <cassert>
#include <cstdio>
struct Case {
    unsigned mask, fail, seen=0, calls=0;
    uint64_t words[12]{};
    hsw_wait waits[12]{};
    bool lost=false;
    explicit Case(unsigned m,unsigned f) : mask(m), fail(f) {
        for(unsigned i=0;i<12;i++) {
            waits[i] = {&words[i],nullptr};
            hsw_signal(&words[i],(m>>i)&1 ? VK_EVENT_RESET : VK_EVENT_SET);
        }
    }
};
static const hsw_wait* at(void* p,uint32_t i) {
    auto &c=*static_cast<Case*>(p);
    return (i%3==0 && !(c.mask>>i&1)) ? nullptr : &c.waits[i];
}
static bool lost(void* p){ return static_cast<Case*>(p)->lost; }
static VkResult dispatch(void* p,uint32_t first,uint32_t end) {
    auto &c=*static_cast<Case*>(p);
    assert(first==c.seen && first<end && end<=12);
    for(unsigned i=first;i<end;i++)
        assert(hsw_status(&c.words[i])==VK_EVENT_SET);
    ++c.calls;
    if(c.fail==c.calls) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    c.seen=end;
    if(end<12){
        assert(hsw_status(&c.words[end])==VK_EVENT_RESET);
        hsw_signal(&c.words[end],VK_EVENT_SET);
    }
    return VK_SUCCESS;
}
int main(){
    unsigned cases=0;
    for(unsigned m=0;m<4096;m+=2){
        unsigned groups=1+__builtin_popcount(m);
        for(unsigned f=0;f<=groups;f++){
            Case c(m,f);
            VkResult r=hsw_submit_groups(&c,12,at,dispatch,lost);
            if(f==0) assert(r==VK_SUCCESS && c.seen==12 && c.calls==groups);
            else assert(r==VK_ERROR_OUT_OF_DEVICE_MEMORY && c.seen<12 && c.calls==f);
            ++cases;
        }
    }
    Case c(1,0);c.lost=true;
    assert(hsw_submit_groups(&c,12,at,dispatch,lost)==VK_ERROR_DEVICE_LOST && c.calls==0);
    printf("pointer_bits=%zu dependency_patterns=2048 dispatch_trials=%u lost_before_send=pass\n",8*sizeof(void*),cases);
}
