// SPDX-License-Identifier: MIT
// Structural count only. Emit in template order and share identical nodes.
// Count the temporary values still needed after each step. Neither the
// schedule nor these scalar values are physical V3D registers.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "binary32.hpp"
#include "before.hpp"
#include "nested.hpp"
namespace model {
struct Word { unsigned id; };
using Args=std::array<unsigned,3>;
struct Node { std::string op; Args args; };
std::vector<Node> nodes;
std::map<std::pair<std::string,Args>,unsigned> index;
Word op(std::string name,Word x={},Word y={},Word z={}) {
    Args args{x.id,y.id,z.id};
    auto [it,fresh]=index.emplace(std::make_pair(name,args),nodes.size());
    if(fresh) nodes.push_back({name,args});
    return {it->second};
}
struct Emit {
    using Word=model::Word;
    Word pick(Word cond,Word a,Word b) const {return op("select",cond,a,b);}
    Word constant(unsigned n) const {return op("#"+std::to_string(n));}
};
#define BINARY(name) Word name(Word x,Word y){return op(#name,x,y);}
BINARY(operator+) BINARY(operator-) BINARY(operator&) BINARY(operator|)
BINARY(operator^) BINARY(operator>>) BINARY(operator<<) BINARY(operator<)
BINARY(operator==) BINARY(product24) BINARY(signed24)
BINARY(upper_clamp) BINARY(times)
#undef BINARY
Word estimate(Word x,bool r){return op(r?"rsqrt":"rcp",x);}
Word floor_shift(Word x,unsigned n){return op("asr",x,Emit{}.constant(n));}
struct Metric { unsigned ops=0,peak=0,ticks=0; };
template<class Math>
Metric run(bool root) {
    index.clear();
    nodes.clear();
    op("#0");
    const Word d=op("#w");
    std::array<Word,3> out;
    for(unsigned i=0;i<3;++i) {
        Word x=op("#x"+std::to_string(i));
        out[i]=root ? Math{}.root(x,true,int(i)-1) : Math{}.div(x,d);
    }
    std::vector<unsigned> last(nodes.size(),0);
    for(auto w:out) last[w.id]=nodes.size();
    for(unsigned i=nodes.size()-1;i;--i) if(last[i])
        for(auto j:nodes[i].args) if(j) last[j]=std::max(last[j],i);
    Metric m{};
    for(unsigned i=1;i<nodes.size();++i){
        if(!last[i] || nodes[i].op[0]=='#')continue;
        ++m.ops;
        unsigned n=0;
        for(unsigned j=1;j<=i;++j) n+=last[j]>i && nodes[j].op[0]!='#';
        m.peak=std::max(n,m.peak);
        m.ticks+=n;
    }
    return m;
}
}
int main() {
    using namespace model;
    for(bool root:{false,true}) {
        const auto a=root?run<nested::Normal<Emit>>(true):run<before::Normal<Emit>>(false);
        const auto b=run<binary32::Normal<Emit>>(root);
        std::printf("model=%s nodes=%u->%u peak=%u->%u live_steps=%u->%u\n",
            root?"paired3":"divide3",a.ops,b.ops,a.peak,b.peak,a.ticks,b.ticks);
        assert(b.ops<a.ops);
    }
}
