// SPDX-License-Identifier: MIT
// Read a complete private command.log. Device and route verification stay
// with the operator. This program never awards an official benchmark score.
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using U = std::uint64_t;
using S = std::string;
static void check(bool ok, const char *why) {
    if (!ok) throw std::runtime_error(why);
}
struct Fields {
    std::istringstream in;
    explicit Fields(const S &line) : in(line) {}
    S take(const S &prefix) {
        S t;
        check(bool(in >> t) && t.compare(0, prefix.size(), prefix) == 0, "field");
        return t.substr(prefix.size());
    }
    void end() { S extra; check(!(in >> extra), "trailing field"); }
    static U number(const S &s) {
        U n = 0;
        auto r = std::from_chars(s.data(), s.data() + s.size(), n);
        check(r.ec == std::errc{} && r.ptr == s.data() + s.size() && n < (1ULL<<52), "integer");
        return n;
    }
    U get(const S &prefix) { return number(take(prefix)); }
    std::array<U,4> bucket(const S &key, bool detail) {
        S t = take(key);
        std::array<U,4> a{};
        for (int i = detail ? 0 : 1; i <= 3; ++i) {
            auto sep = t.find('/');
            check((sep == S::npos) == (i == 3), "bucket arity");
            a[i] = number(t.substr(0, sep));
            if (i < 3) t.erase(0, sep + 1);
        }
        check((!detail || a[0] >= a[1]) && a[0] <= 65536 && a[1] <= 65536 &&
              a[2] <= 60000000 && a[3] <= a[2] && a[2] <= a[1] * a[3], "bucket range");
        return a;
    }
};
struct Result {
    U windows=0, elapsed=0, acquire=0, fence=0, waits=0, submit=0, present=0, lock=0;
    U checks=0, frame=0, transfer=0, status=0, reset=0;
};
static Result read_trace(std::istream &in, U depth) {
    Result total;
    bool swap=false, ready=false, running=false, done=false, first=true;
    U last=0, samples=0;
    S line, pending;
    while (std::getline(in, line)) {
        check(line.size() < 200000 && line.find('\0') == S::npos, "line");
        if (!pending.empty()) check(line.rfind("GRAPH_WSI ",0)==0, "unpaired detail");
        if (line.rfind("GRAPH_SWAP ",0)==0) {
            check(!swap && line=="GRAPH_SWAP mode=0 images=4 width=640 height=360", "swap");
            swap=true;
        } else if (line.rfind("Q_READY ",0)==0) {
            check(swap && !ready && line=="Q_READY x11 640x360 lean", "ready");
            ready=true;
        } else if (line.rfind("Q_START ",0)==0) {
            check(ready && !running && !done && line.rfind("Q_START active ",0)==0 &&
                  line.find("V3DV Mesa Mesa 27.0.0-devel (git-5040b58efe)")!=S::npos &&
                  line.find("vsync=0 cap=0 size=(640, 360) scale=1.0 taa=false")!=S::npos,"start");
            running=true;
        } else if (line.rfind("Q_MEASURE ",0)==0) {
            check(running && !done, "measure");
            Fields q(line); q.take("Q_MEASURE");
            samples=q.get("n=");
            U draws=q.get("draws=");
            auto fps=q.take("fps="); size_t used=0;
            double value=std::stod(fps,&used);
            check(used==fps.size() && std::isfinite(value) && value>0, "fps");
            U p99=q.get("p99us="), worst=q.get("worstus=");
            check(worst>=p99 && p99 && q.get("over=")<=samples && q.get("hidden=")==0 &&
                  q.take("taa=")=="false" && q.get("missed=")==0 && q.take("uncapped=")=="true" &&
                  q.take("native=")=="true" && q.get("calls=")==draws && draws==samples+1 &&
                  q.take("throughput=")=="true","settings");
            q.end();
            running=false; done=true;
        } else if (line.rfind("GRAPH_FENCE ",0)==0) {
            check(depth!=0 && swap, "unexpected detail");
            pending=line;
        } else if (line.rfind("GRAPH_WSI ",0)==0) {
            Fields w(line); w.take("GRAPH_WSI");
            const U thread=w.get("thread="), end=w.get("end_us="), dt=w.get("interval_us=");
            check(swap && thread==1 && end>last && dt>0 && end-last>=dt && dt<60000000 &&
                  w.get("failures=")==0, "window");
            last=end;
            auto a=w.bucket("acquire=",false), f=w.bucket("fence=",false),
                 s=w.bucket("submit=",false), p=w.bucket("present=",false), l=w.bucket("queue_lock=",false);
            w.end();
            U checks=0, frame=0, transfer=0, status=0, reset=0;
            if (depth) {
                Fields d(pending); d.take("GRAPH_FENCE");
                check(d.get("thread=")==thread && d.get("end_us=")==end &&
                      d.get("depth=")==depth && d.get("errors=")==0,"identity");
                auto b=d.bucket("frame=",true), c=d.bucket("transfer=",true), u=d.bucket("other=",true);
                status=d.get("status_us="); reset=d.get("reset_us="); d.end();
                check(u[0]==0 && b[1]+c[1]==f[1] && b[2]+c[2]==f[2] &&
                      std::max(b[3],c[3])==f[3],"attribution");
                checks=b[0]; frame=b[2]; transfer=c[2];
                pending.clear();
            }
            if (!running) continue;
            if (first) { first=false; continue; } // Can straddle warmup.
            check(a[1]==512 && p[1]==512 && s[1]==1024 && l[1]==1536 &&
                  (!depth || checks==512), "jobs");
            check(a[2]+f[2]+s[2]+p[2]+l[2]+status+reset<=dt,"time budget");
            ++total.windows;
            total.elapsed+=dt; total.acquire+=a[2]; total.fence+=f[2]; total.waits+=f[1];
            total.submit+=s[2]; total.present+=p[2]; total.lock+=l[2];
            total.checks+=checks; total.frame+=frame; total.transfer+=transfer;
            total.status+=status; total.reset+=reset;
        } else {
            check(line.rfind("GRAPH_",0)!=0 && line.find("ERROR:")==S::npos &&
                  line.find("Q_REFUSE")==S::npos,"diagnostic");
        }
    }
    check(in.eof() && !in.bad() && pending.empty() && done && total.windows>0 &&
          total.windows*512<=samples+1 && samples+1<=total.windows*512+1024, "coverage");
    return total;
}
int main(int argc, char **argv) {
    try {
        check(argc==3,"usage: reader legacy|2|3 command.log");
        S mode=argv[1];
        check(mode=="legacy" || mode=="2" || mode=="3","mode");
        std::ifstream file(argv[2]); check(bool(file),"file");
        auto t=read_trace(file,mode=="legacy"?0:Fields::number(mode));
        double p=512.0*t.windows;
        std::cout<<std::fixed<<std::setprecision(3)<<"DIAGNOSTIC mode="<<mode
                 <<" presents="<<512*t.windows<<" interval_us="<<t.elapsed/p
                 <<" waits="<<t.waits<<" fence_us="<<t.fence/p<<" acquire_us="<<t.acquire/p
                 <<" combined_us="<<(t.fence+t.acquire)/p<<" submit_us="<<t.submit/p
                 <<" present_us="<<t.present/p<<" lock_us="<<t.lock/p;
        if (mode!="legacy")
            std::cout<<" frame_us="<<t.frame/p<<" transfer_us="<<t.transfer/p
                     <<" status_us="<<t.status/p<<" reset_us="<<t.reset/p;
        std::cout<<'\n';
        return 0;
    } catch(const std::exception &e) {
        std::cerr<<"REFUSED "<<e.what()<<'\n';
        return 1;
    }
}
