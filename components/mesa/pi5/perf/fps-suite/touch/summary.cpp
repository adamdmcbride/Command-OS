// SPDX-License-Identifier: MIT
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
using V=unsigned long long;
static void need(bool yes) {
    if(!yes){std::cerr<<"HOLD malformed or incomplete trace\n"; std::exit(1);}
}
static std::string line() {
    std::string s;need(bool(std::getline(std::cin,s)));return s;
}
static V field(std::istringstream &in,const std::string& prefix) {
    std::string s;
    need(bool(in>>s) && s.compare(0,prefix.size(),prefix)==0);
    auto digits=s.substr(prefix.size());
    need(!digits.empty() && digits.size()<=12 && digits.find_first_not_of("0123456789")==std::string::npos);
    return std::stoull(digits);
}
int main() {
    std::istringstream first(line());
    std::string tag;
    first>>tag;
    need(tag=="FIRST_TOUCH" && field(first,"bytes=")==16777216);
    auto page=field(first,"page=");
    need((page==4096 || page==16384 || page==65536) && field(first,"rounds=")==8 && first.eof());
    struct Group {
        std::array<V,4> ns{},faults{};
        V switches=0;
    } groups[2][4];
    const char *modes[]={"default","nohuge"};
    const char *ops[]={"cold","warm","linear","stride4051"};
    for(unsigned i=0;i<8;++i) for(unsigned j=0;j<4;++j) {
        unsigned choice=i%4==1 || i%4==2;
        auto& g=groups[choice][j];
        auto row=line();
        const std::string head="TOUCH "+std::to_string(i)+" "+modes[choice]+" "+ops[j]+" ";
        need(row.compare(0,head.size(),head)==0);
        std::istringstream fields(row.substr(head.size()));
        const auto t=field(fields,"ns="),f=field(fields,"minor=");
        need(t>0 && t<8000000000ULL && (j || f) && field(fields,"major=")==0);
        g.switches+=field(fields,"switches=");
        need(fields.eof());
        g.ns[i/2]=t;g.faults[i/2]=f;
    }
    need(line()=="FIRST_TOUCH_PASS" && std::cin.peek()==EOF);
    auto median=[](auto v){std::sort(v.begin(),v.end());return (v[1]+v[2])/2.0;};
    for(unsigned c=0;c<2;++c) for(unsigned j=0;j<4;++j) {
        const auto& g=groups[c][j];
        std::printf("%s %s n=4 median_ns=%.1f median_minor=%.1f total_switches=%llu\n",
            modes[c],ops[j],median(g.ns),median(g.faults),g.switches);
    }
}
