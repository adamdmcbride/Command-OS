// SPDX-License-Identifier: MIT
// Compile the two Mesa loop bodies directly. Only the edge sink and
// the descriptors around the interval arrays are supplied by this test.
#include <algorithm>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>

#include <string>
#include <vector>
using U = uint32_t;
using Q = uint64_t;
using I = int32_t;
using Seq = std::vector<Q>;
struct Intervals {
    std::vector<I> start, end;
    explicit Intervals(U n) : start(n,INT32_MAX),end(n,-1) {}
    void touch(U t,I at) {
        start.at(t)=std::min(start.at(t),at);
        end.at(t)=std::max(end.at(t),at);
    }
};
struct Info {bool unused=false;};
struct Device {int ver; U offset() const {return ver==42?6:1;}};
#ifdef MESA_GRAPH
#include "util/ralloc.h"
#include "util/register_allocate.h"
struct Registers {
    ra_regs *regs=ra_alloc_reg_set(nullptr,64,true);
    ra_class *cl=ra_alloc_reg_class(regs);
    Registers() {
        for(U i=0;i<64;++i)ra_class_add_reg(cl,i);
        ra_set_finalize(regs,nullptr);
    }
    ~Registers(){ralloc_free(regs);}
};
static Registers bank;
struct Graph {
    Seq edges;
    ra_graph *mesa=nullptr;
    void start(U count) {
        mesa=ra_alloc_interference_graph(bank.regs,count);
        for(U i=0;i<count;++i)ra_set_node_class(mesa,i,bank.cl);
    }
    void release() {ralloc_free(mesa);mesa=nullptr;}
    void color(U count) {
        start(count);
        for(Q e:edges) ra_add_node_interference(mesa,e>>32,U(e));
    }
};
static unsigned colored,uncolored;
static void compare_graphs(Graph &a,Graph &b,U n) {
    a.color(n); b.color(n);
    const bool assigned=ra_allocate(a.mesa);
    assert(assigned==ra_allocate(b.mesa));
    if (assigned) {
        for(U i=0;i<n;++i)
            assert(ra_get_node_reg(a.mesa,i)==ra_get_node_reg(b.mesa,i));
        ++colored;
    } else ++uncolored;
    a.release(); b.release();
}
#else
struct Graph { Seq edges; Q digest=0; };
#endif
struct Compiler {
    U num_temps;
    const I *temp_start, *temp_end;
    Device *devinfo;
    Graph *g;
    struct { Info *info; } nodes;
};
static U temp_to_node(Compiler *c,U i) {return i+c->devinfo->offset();}
#include "predicate.inc"
static Q calls;
template<bool inspect> static inline void edge(Graph *g,U a,U b) {
    const Q code=(Q(a)<<32)|b;
    if constexpr(inspect) g->edges.push_back(code);
#ifdef MESA_GRAPH
    else ra_add_node_interference(g->mesa,a,b);
#else
    else g->digest=g->digest*31+code;
#endif
}
template<bool inspect> static inline bool hit(I a,I b,I x,I y) {
    if constexpr(inspect) ++calls;
    return interferes(a,b,x,y);
}
#define ra_add_node_interference(g,a,b) edge<inspect>(g,a,b)
#define interferes(a,b,x,y) hit<inspect>(a,b,x,y)
template<bool inspect> [[gnu::noinline]] void old_loop(Compiler *c) {
#include "original.inc"
}
#if defined(__aarch64__) && defined(__ARM_NEON)
#define v3d_compile Compiler
template<bool inspect>
#include "trim.inc"
#undef v3d_compile
#endif
#define v3d_compile Compiler
#define add_block_interferences(c) add_block_interferences<inspect>(c)
template<bool inspect> [[gnu::noinline]]
#include "dispatch.inc"
#undef add_block_interferences
#undef v3d_compile
#undef ra_add_node_interference
#undef interferes
static Q passed, comparisons, reduced, total_edges;
static void verify(const Intervals &a, int ver=71) {
    const U size=U(a.start.size());
    Graph first,second;
    Device dev{ver};
    std::vector<Info> flags(size+dev.offset()), check(size+dev.offset());
    Compiler c{size,a.start.data(),a.end.data(),&dev,&first,{flags.data()}};
    calls=0; old_loop<true>(&c);
    const Q all=calls;
    c.g=&second; c.nodes.info=check.data(); calls=0;
    add_temp_interferences<true>(&c);
    assert(all==Q(size)*(size-1)/2 && calls<=all && first.edges==second.edges);
    if(ver!=71 || size<160) assert(all==calls);
    for(U i=0;i<size+dev.offset();++i) assert(flags[i].unused==check[i].unused);
#ifdef MESA_GRAPH
    compare_graphs(first,second,size+dev.offset());
#endif
    ++passed; comparisons+=all; reduced+=calls; total_edges+=first.edges.size();
}
using Clock=std::chrono::steady_clock;
static void measure(const Intervals &a,const std::string &name) {
    Device dev{71};
    const U n=U(a.start.size());
    std::vector<Info> flags(n+dev.offset());
    Graph g;
    Compiler c{n,a.start.data(),a.end.data(),&dev,&g,{flags.data()}};
    const U rounds=std::max(1u,24000000u/n/n);
    auto time=[&](bool opt) {
#ifndef MESA_GRAPH
        g.digest=0;
#endif
        auto start=Clock::now();
        for(U i=0;i<rounds;++i) {
#ifdef MESA_GRAPH
            g.start(n+dev.offset());
#endif
            if(opt) add_temp_interferences<false>(&c); else old_loop<false>(&c);
#ifdef MESA_GRAPH
            g.release();
#endif
        }
        double us=std::chrono::duration<double,std::micro>(Clock::now()-start).count()/rounds;
#ifdef MESA_GRAPH
        return std::pair(us,0);
#else
        return std::pair(us,g.digest);
#endif
    };
    std::vector<double> base,trial;
    for(int r=0;r<10;++r) {
        auto x=time(r%2),y=time(!(r%2));
        assert(x.second==y.second);
        if(r>=2) {base.push_back(r%2?y.first:x.first);trial.push_back(r%2?x.first:y.first);}
    }
    auto med=[](auto &v){std::sort(v.begin(),v.end());return (v[3]+v[4])/2;};
    const Q before=comparisons,after=reduced;
    verify(a);
    printf("%s\t%u\t%llu\t%llu\t%.3f\t%.3f\n",name.c_str(),n,comparisons-before,reduced-after,med(base),med(trial));
}
static void archive(const char *file) {
    // Number first/last printed occurrences in each final VIR listing.
    // These reproduce local use patterns, not control-flow liveness.
    std::ifstream in(file);
    assert(in);
    std::string s;
    bool on=false;
    U seq=0, count=0;
    std::vector<std::pair<U,U>> marks;
    while(std::getline(in,s)) {
        if(s.ends_with(" VIR:") && !s.ends_with("pre-opt VIR:")) {
            assert(!on);on=true;seq=0;marks.clear();continue;
        }
        if(!on) continue;
        if(s.ends_with(" QPU:")) {
            assert(!marks.empty());U n=0;
            for(auto [reg,ip]:marks) n=std::max(n,reg+1);
            Intervals a(n);
            for(auto [reg,ip]:marks) a.touch(reg,ip);
            measure(a,"archive"+std::to_string(++count));
            on=false;continue;
        }
        if(!s.starts_with("MESA: info: ") || s.find("BLOCK")!=s.npos)continue;
        for(size_t i=12;i+1<s.size();++i) {
            if(s[i]!='t'|| (s[i-1]!=' ' && s[i-1]!=',' && s[i-1]!='-') ||
               s[i+1]<'0'||s[i+1]>'9') continue;
            const auto idx=std::stoul(s.substr(i+1));assert(idx<16384);
            marks.emplace_back(idx,seq);
        }
        ++seq;
    }
    assert(count==3 && !on);
}
int main(int argc,char **argv) {
    assert(argc==2);
    std::mt19937 rng(3341);
    // Every possible first mask, one-hot masks in subsequent groups,
    // unaligned reads, and each scalar tail length.
    for(U mask=0;mask<256;++mask) {
        U n=160+(mask&7);
        Intervals a(n);
        for(U i=0;i<n;++i){a.start[i]=5;a.end[i]=5;}
        a.start[0]=1;a.end[0]=5;
        for(U k=0;k<8;++k) {
            if(mask & (1u<<k)){a.start[1+k]=2;a.end[1+k]=3;}
            a.start[9+9*k]=2;
            a.end[9+9*k]=4;
        }
        verify(a);verify(a,42);
    }
    for(U n:{0,1,2,15,16,17,95,96,97,127,128,159,160,161,255,256,257,4095,4096,4097,8191,8192,8193}) {
        Intervals a(n);
        for(U i=0;i<n;++i){a.touch(i,i);a.touch(i,i+1);}
        if(n>2){a.start[n-1]=INT32_MIN;a.end[n-1]=INT32_MAX;}
        verify(a); if(n<512)verify(a,42);
    }
    for(U r=0;r<1800;++r) {
        U n=rng()%321;
        Intervals a(n);
        for(U i=0;i<n;++i) {
            I start=I(rng()%501)-10;
            if(r%3)start=i;
            switch(rng()%12) {
                case 0:break;
                case 1:a.touch(i,start);break;
                case 2:a.start[i]=2;a.end[i]=-1;break;
                case 3:a.start[i]=INT32_MIN;a.end[i]=INT32_MAX;break;
                default:a.touch(i,start);a.touch(i,start+I(rng()%29));
            }
        }
        verify(a,r%8?71:42);
    }
    puts("profile\ttemps\tbase_pairs\ttrial_scalar_pairs\tbase_us\ttrial_us");
    archive(argv[1]);
    for(U n:{128,512,2048,4096}) {
        Intervals a(n);
        for(U i=0;i<n;++i){a.touch(i,i);a.touch(i,i+I(rng()%41));}
        measure(a,"ordered");
        a.touch(n-1,0);
        measure(a,"late_payload");
        for(U j=1;j<n;++j) { U k=rng()%(j+1);std::swap(a.start[j],a.start[k]);std::swap(a.end[j],a.end[k]); }
        measure(a,"permuted");
        for(U j=0;j<n;++j) {a.start[j]=0;a.end[j]=100;}
        if(n<=512) measure(a,"dense");
    }
#ifdef MESA_GRAPH
    printf("graph identical_assignments=%u identical_refusals=%u\n",colored,uncolored);
#endif
    printf("PASS cases=%llu edges=%llu original_pairs=%llu scalar_pairs=%llu\n",passed,total_edges,comparisons,reduced);
}
