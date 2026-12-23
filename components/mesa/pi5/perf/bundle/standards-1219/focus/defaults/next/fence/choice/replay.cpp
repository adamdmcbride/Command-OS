// SPDX-License-Identifier: MIT
// Exercise the real pool selector and fence/reset call sequence, with a
// synchronous recording driver. No GPU, scheduling or speed is simulated.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

[[noreturn]] static void fail(const char *what) {
    std::fprintf(stderr,"REJECT %s\n",what);
    std::exit(1);
}
static void require(bool ok,const char *why) { if (!ok) fail(why); }
struct Mutex {
    bool held=false;
    void lock(){ require(!held,"double lock"); held=true; }
    void unlock(){ require(held,"unlock"); held=false; }
};
struct MutexLock {
    Mutex &m;
    explicit MutexLock(Mutex &m):m(m){m.lock();}
    ~MutexLock(){m.unlock();}
};
using U=uint32_t;
struct List : std::vector<U> { bool is_empty() const {return empty();} void remove_at(U n){require(n<size(),"list"); erase(begin()+n);} };
struct Buffer { U id; };
namespace Math {
    static U next_power_of_2(U n) { U x=1; while(x<n) x*=2;return x; }
}
namespace RDD {
    using SemaphoreID=U;
    enum { COMMAND_BUFFER_TYPE_PRIMARY, BUFFER_USAGE_TRANSFER_FROM_BIT, MEMORY_ALLOCATION_TYPE_CPU };
}
template<class T> using VectorView=std::vector<T>;
struct Driver {
    U complete=0, probes=0;
    bool fence_is_signaled(U key) {
        require(key>=1 && key<=4 && !waits,"probe order");
        U flag=1u<<(key-1);
        require(!(probes & flag),"duplicate query");
        probes|=flag;
        return complete & flag;
    }
    U waits=0, submits=0, growth=0, freed=0, barriers=0, resets=0, last=0, starts=0;
    U fence_create(){return 1;}
    U command_pool_create(U,int){return 1;}
    U command_buffer_create(U){return 1;}
    void fence_wait(U key){require(waits==0,"extra wait");++waits;last=key;}
    void command_pool_reset(U key){require(last==key && waits==resets+1,"reset before wait");++resets;}
    void command_queue_execute_and_present(U, List, U, const std::vector<U> &, U, List){++submits;}
    void command_buffer_begin(U){++starts;}
    void command_buffer_end(U){}
    void buffer_free(Buffer b){require(b.id && resets==waits,"free order");++freed;}
    Buffer buffer_create(U size,int,int,U){require(!growth,"double growth");growth=size;return {90};}
};
#define MAX std::max
#define DEV_ASSERT(x) require(x, "invariant")
#define memnew(T) new T
namespace stock {
#include "mock.hpp"
#include "a/actual.inc"
}
namespace trial {
#include "mock.hpp"
#include "b/actual.inc"
}
#undef memnew
#undef DEV_ASSERT
#undef MAX

enum State { idle, recording, submitted };
struct Slot { U capacity, used; State state; };
using Pool=std::array<Slot,4>;
struct Outcome { U chosen, offset, waits, submits, growth, freed, probes; };
template<class Device>
static Outcome replay(const Pool &p,U count,U bytes,U alignment,U ready=0) {
    Device d;
    d.storage.complete=ready;
    d.transfer_worker_pool_size=count;
    for (U i=0;i<count;++i) {
        auto *w=new typename Device::TransferWorker;
        d.transfer_worker_pool[i]=w;
        d.transfer_worker_pool_available_list.push_back(i);
        w->index=i;
        w->staging_buffer_size_allocated=p[i].capacity;
        w->staging_buffer_size_in_use=p[i].used;
        w->max_transfer_size=p[i].used;
        w->recording=p[i].state==recording;
        w->submitted=p[i].state==submitted;
        w->operations_counter=10+i;
        if (w->submitted) w->operations_submitted=w->operations_counter;
        w->command_buffer=w->command_fence=w->command_pool=w->staging_buffer.id=i+1;
    }
    U offset=~0u;
    auto *w=d._acquire_transfer_worker(bytes,alignment,offset);
    auto &r=d.storage;
    const U index=w->index;
    require(index<std::max(1u,count) && w->recording && !w->submitted &&
            w->thread_mutex.held && !d.transfer_worker_pool_mutex.held, "return state");
    require(d.transfer_worker_pool_size==std::max(1u,count),"pool size");
    require(!alignment || offset%alignment==0,"unaligned offset");
    require(offset+bytes==w->staging_buffer_size_in_use &&
            offset+bytes<=w->staging_buffer_size_allocated,"overrun");
    require(r.waits==r.resets && r.barriers==r.waits,"wait/reset/barrier");
    if (r.waits) require(r.last==index+1 && !offset && r.starts==1,"wrong fence");
    for (U i=0;i<count;++i) {
        const auto &slot=*d.transfer_worker_pool[i];
        require(slot.thread_mutex.held==(i==index) && !slot.operations_mutex.held,"lock ownership");
        if (i!=index) require(slot.submitted==(p[i].state==submitted) &&
            slot.recording==(p[i].state==recording) && slot.staging_buffer_size_in_use==p[i].used &&
            slot.staging_buffer_size_allocated==p[i].capacity && !slot.operations_processed,"other slot changed");
    }
    d._release_transfer_worker(w);
    auto &list=d.transfer_worker_pool_available_list;
    require(!w->thread_mutex.held && !d.transfer_worker_pool_mutex.held &&
            list.size()==d.transfer_worker_pool_size && list.back()==index,"release");
    for (U i=0;i<list.size();++i) require(std::count(list.begin(),list.end(),i)==1,"duplicate");
    return {index,offset,r.waits,r.submits,r.growth,r.freed,r.probes};
}
static uint64_t cases, changed, unchanged, waits, old_allocs, new_allocs, queries;
static void check(const Pool &p,U n,U bytes,U alignment,U ready) {
    auto a=replay<stock::RenderingDevice>(p,n,bytes,alignment,ready);
    auto b=replay<trial::RenderingDevice>(p,n,bytes,alignment,ready);
    ++cases;
    waits+=a.waits;old_allocs+=!!a.growth;new_allocs+=!!b.growth;
    require(a.waits==b.waits && a.submits==b.submits,"sync count");
    U expected=a.chosen,probes=0;
    if (a.growth && n && std::all_of(p.begin(),p.begin()+n,[](Slot s){return s.state==submitted;})) {
        for (U i=0;i<n;++i) if (p[i].capacity>=bytes) {
            probes|=1u<<i;
            ++queries;
            if (ready & (1u<<i)) { expected=i;break; }
        }
    }
    require(b.chosen==expected && probes==b.probes && !a.probes,"wrong fallback");
    if (a.chosen!=b.chosen) {
        require(a.waits==1 && !a.submits && a.growth && a.freed==1 &&
                !b.growth && !b.freed && !a.offset && !b.offset &&
                (ready & (1u<<b.chosen)),"unnecessary change");
        ++changed;
    } else {
        require(a.offset==b.offset && a.growth==b.growth && a.freed==b.freed,"unchanged choice");
        if (probes) ++unchanged;
    }
}
int main() {
    Pool p{{{16384,16384,submitted},{32768,16384,submitted}}};
    for (U ready=0;ready<4;++ready) {
        auto b=replay<trial::RenderingDevice>(p,2,24576,256,ready);
        require(b.chosen==!!(ready&2) && b.growth==((ready&2)?0u:32768u) && b.waits==1,"witness");
    }
    std::puts("WITNESS bytes=24576 waits=1 undersized_only_ready=keep larger_ready=reuse");
    std::vector<Slot> slots;
    for (U cap:{16384u,32768u,65536u}) {
        slots.push_back({cap,0,idle});
        for (U used:{1u,cap/2,cap-1,cap})
            for (State state:{recording,submitted}) slots.push_back({cap,used,state});
    }
    for (U n=0;n<=3;++n) {
        U limit=1;
        for (U i=0;i<n;++i) limit*=slots.size();
        for (U k=0;k<limit;++k) {
            U v=k;
            for (U i=0;i<n;++i) {p[i]=slots[v%slots.size()];v/=slots.size();}
            for (U align:{0u,1u,3u,256u})
                for (U bytes:{1u,16383u,16384u,16385u,24576u,32768u,32769u,65536u,65537u})
                    for (U ready=0;ready<(1u<<n);++ready) check(p,n,bytes,align,ready);
        }
    }
    const Slot four[]={{16384,16384,submitted},{32768,16384,submitted},
        {65536,65535,submitted},{65536,1,submitted},{16384,255,recording},{32768,0,idle}};
    for (Slot a:four) for (Slot b:four) for (Slot c:four) for (Slot d:four)
        for (U ready=0;ready<16;++ready) for (U bytes:{16384u,24576u,32768u,32769u,65536u})
            check({a,b,c,d},4,bytes,256,ready);
    require(changed && unchanged && old_allocs-new_allocs==changed,"coverage");
    std::printf("READY_PASS cases=%llu eliminated=%llu creates=%llu/%llu waits_each=%llu queries=%llu unchanged_busy=%llu\n",
        (unsigned long long)cases,(unsigned long long)changed,(unsigned long long)old_allocs,
        (unsigned long long)new_allocs,(unsigned long long)waits,(unsigned long long)queries,
        (unsigned long long)unchanged);
}
