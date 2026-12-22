// SPDX-License-Identifier: GPL-2.0
// Userspace-only comparison of the exact xHCI remainder helper.
#include "types.inc"
namespace base {
#include "stock.inc"
}
namespace trial {
#include "trial.inc"
}
struct Request {
    xhci_hcd host;
    urb pipe;
    u32 count, chunk;
};

template<bool candidate> static __attribute__((noinline)) u32 cost(Request &r) {
    u32 sum = 0;
    for (u32 i = 0; i < r.count; ++i) {
        if constexpr (candidate)
            sum += trial::xhci_bulk_remainder(&r.host, r.chunk * i, r.chunk, r.count * r.chunk, &r.pipe, i+1 < r.count);
        else
            sum += base::xhci_td_remainder(&r.host, r.chunk * i, r.chunk, r.count * r.chunk, &r.pipe, i+1 < r.count);
    }
    return sum;
}

static void verify(){
    u64 checked = 0;
    for (u32 version : {0x96u,0x100u,0x110u})
    for (u32 quirk : {0u,1u})
    for (u32 maxp=1; maxp<=2048; ++maxp)
    for (u32 len : {0u,1u,maxp-1,maxp,maxp+1,31*maxp-1,31*maxp,31*maxp+1,
                    65535u,65536u,65537u,1048573u,2147483647u})
    for (u32 pieces : {1u,2u,3u,16u}) {
        xhci_hcd h{version,quirk};
        urb u{0,maxp};
        for (u32 j=0, offset=0; j<pieces; ++j) {
            u32 end=u64(len)*(j+1)/pieces, bytes=end-offset;
            for (bool more : {false,true}) {
                u32 old=base::xhci_td_remainder(&h,offset,bytes,len,&u,more);
                CHECK(old==trial::xhci_td_remainder(&h,offset,bytes,len,&u,more));
                if (more == (end < len))
                    CHECK(old==trial::xhci_bulk_remainder(&h,offset,bytes,len,&u,more));
                u64 expected=0;
                if(version<0x100 && !quirk) expected=(len-offset)/1024;
                else if(more && end && bytes!=len) {
                    u64 consumed=version<0x100 ? offset : end;
                    expected=(u64(len)+maxp-1)/maxp - consumed/maxp;
                }
                CHECK(old==expected);
                ++checked;
            }
            offset=end;
        }
    }
    std::printf("USB_PASS comparisons=%llu\n",(unsigned long long)checked);
}

int main(int argc,char **argv){
    if(argc==1){verify();return 0;}
    if(argc!=2 || std::string_view(argv[1])!="--bench")return 64;
    using Clock=std::chrono::steady_clock;
    std::array<Request,256> rows{};
    for (unsigned set=0; set<10; ++set) {
        unsigned i=0;
        for(auto &r:rows) {
            r.host={set==6 ? 0x96u : 0x110u,0};
            r.pipe={0,set==4 ? 3+i*2 : 1u<<(6+i%5)};
            if (set >= 7) r.pipe.ep = set==9 ? 512 : 1024;
            r.chunk=512+(i*197%30000);
            r.count=set<4 ? std::array<u32,4>{1,2,4,16}[set] :
                    set==8 ? 16 : set==5 ? 1+(i*73%16) : 2;
            ++i;
        }
        for(int k=-2;k<16;++k){
            u64 ns[2]{}, sum[2]{};
            for(int turn=0;turn<2;++turn){
                int a=turn^((k+2)&1);
                auto fn=a ? cost<true> : cost<false>;
                auto start=Clock::now();
                for(int n=0;n<4096;++n)for(auto &r:rows)sum[a]+=fn(r);
                ns[a]=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
            }
            CHECK(ns[0] && ns[1] && sum[0]==sum[1]);
            if(k>=0)std::printf("%u %d %llu %llu %llu\n",set,k,(unsigned long long)ns[0],
                                (unsigned long long)ns[1],(unsigned long long)sum[0]);
        }
    }
}
