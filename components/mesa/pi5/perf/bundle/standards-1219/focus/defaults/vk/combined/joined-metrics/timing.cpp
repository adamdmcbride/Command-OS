// SPDX-License-Identifier: MIT
// Replay the numeric fields of the fixed-work benchmark and V3D accounting.
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>
using namespace std;
static void check(bool ok) { if(!ok) throw runtime_error("unexpected timing record"); }
struct Counter { long long t, jobs, ns; };
static double med(vector<double> a) {
    check(!a.empty());
    sort(a.begin(),a.end());
    return (a[(a.size()-1)/2]+a[a.size()/2])/2;
}
static void replay(const string &path) {
    ifstream in(path);
    vector<Counter> cs, clean;
    vector<string> rows;
    for(string line;getline(in,line);) {
        istringstream r(line);
        string key,extra;
        r>>key;
        if(key=="csd" || key=="cache_clean") {
            Counter c{};
            check(bool(r>>c.t>>c.jobs>>c.ns) && !(r>>extra));
            check(c.t>0 && c.jobs>=0 && c.ns>=0);
            (key=="csd"?cs:clean).push_back(c);
        } else rows.push_back(line);
    }
    check(cs.size()==6 && clean.size()==6 && rows.size()==84);
    for(int i=0;i<6;i++) {
        check(cs[i].t==clean[i].t);
        if(!i) continue;
        check(cs[i].t>cs[i-1].t);
        for(auto rec:{&cs,&clean}){
            auto a=(*rec)[i-1], b=(*rec)[i];
            check(b.jobs-a.jobs==(i<=2?72:0));
            check(i<=2 ? b.ns>a.ns : b.ns==a.ns);
        }
    }
    size_t at=0;
    for(int k=0;k<2;k++) {
        vector<double> warm1,warm2,first,scores;
        string mode=k?"fp32-vec4":"fp32-scalar",extra;
        double ms=0;
        for(int proc=0;proc<6;proc++) {
            double peak=0;
            for(int i=0;i<6;i++){
                istringstream r(rows.at(at++));
                string tag;
                int id;
                double a,b;
                check(bool(r>>tag>>id>>a>>b) && !(r>>extra));
                check(tag=="PAIR" && i==id && a>0 && b>0 && a<=125 && b<=125);
                ms+=a+b;
                if(!i) first.push_back(a);
                else {warm1.push_back(a);warm2.push_back(b);}
                peak=max(peak,max(512/a,513/b)*65536*(k?4:1)/1e6);
            }
            string name,eq,unit;
            double score;
            istringstream r(rows.at(at++));
            check(bool(r>>name>>eq>>score>>unit) && !(r>>extra));
            check(name==mode && eq=="=" && unit=="GFLOPS" && abs(score-peak)<0.00501);
            scores.push_back(score);
        }
        double gpu=(cs[k+1].ns-cs[k].ns)/1e6;
        double flush=(clean[k+1].ns-clean[k].ns)/1e6;
        check(ms>=gpu);
        cout<<fixed<<setprecision(6)<<path<<" "<<mode<<" "<<med(scores)<<" "<<ms<<" "<<gpu<<" "
            <<(ms-gpu)*1000/72<<" "<<flush*1000/72<<" "<<100*(ms-gpu)/ms<<" "
            <<med(first)<<" "<<med(warm1)<<" "<<med(warm2)<<"\n";
    }
}
int main(int argc,char**argv) {
    if(argc<2) return 2;
    try {
        cout<<"source mode GFLOPS elapsed_ms csd_ms residual_us clean_us residual_pct first_ms warm_single_ms warm_dual_ms\n";
        for(int i=1;i<argc;i++) replay(argv[i]);
    } catch (const exception &e) { cerr<<e.what()<<"\n";return 1; }
}
