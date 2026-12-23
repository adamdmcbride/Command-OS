// SPDX-License-Identifier: MIT
// Parent of one dEQP client inside the operator namespace.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>
using namespace std;
using U=unsigned long long;
namespace fs=std::filesystem;
void need(bool ok,const char *why){if(!ok)throw runtime_error(why);}
U us(){return chrono::duration_cast<chrono::microseconds>(chrono::steady_clock::now().time_since_epoch()).count();}
string get(const string&p){ifstream f(p);string v;need(bool(f>>v),p.c_str());return v;}
U num(const string&s){need(!s.empty()&&s.find_first_not_of("0123456789")==string::npos,"number");return stoull(s);}
U field(const string&p,const string&key){
    ifstream f(p);string k,line;while(getline(f,line)){istringstream in(line);in>>k;if(k==key){string v;in>>v;return num(v);}}
    throw runtime_error(key);
}
struct Health {
    string fan,cool,alarm,z="/sys/class/thermal/thermal_zone0/";
    U samples=0,peak=0,low=~0ULL;
    void find(){
        for(auto& d:fs::directory_iterator("/sys/class/hwmon")){
            auto p=d.path().string()+"/";
            if(fs::exists(p+"in0_lcrit_alarm")){need(alarm.empty(),"multi alarm");alarm=p+"in0_lcrit_alarm";}
            if(get(p+"name")=="pwmfan"){need(fan.empty(),"multi fan");fan=p;}
        }
        for(auto& d:fs::directory_iterator("/sys/class/thermal")){
            auto p=d.path().string()+"/";
            if(d.path().filename().string().find("cooling_device")==0&&get(p+"type")=="pwm-fan"){
                need(cool.empty(),"multi cool");cool=p;
            }
        }
        need(!cool.empty()&&!alarm.empty()&&!fan.empty(),"sensor");
    }
    void sample(){
        U temp=num(get(z+"temp")),cma=field("/proc/meminfo","CmaFree:");
        need(temp>0&&temp<60000&&get(alarm)=="0"&&get(z+"mode")=="enabled","temp/power");
        need(get(z+"policy")=="user_space"&&get(cool+"cur_state")=="4"&&get(fan+"pwm1")=="250"&&get(fan+"pwm1_enable")=="1","fan");
        need(cma>=65536&&field("/proc/vmstat","cma_alloc_fail")==0,"cma");
        peak=max(peak,temp);low=min(low,cma);++samples;
    }
};
struct Point{U id=0,render=0,csd=0;};
Point parse(istream& f){
    string line,key,v,unit,extra;Point p;int seen=0;
    while(getline(f,line)){
        istringstream r(line);if(!(r>>key))continue;
        int bit=key=="drm-driver:"?1:key=="drm-client-id:"?2:key=="drm-engine-render:"?4:key=="drm-engine-csd:"?8:0;
        if(!bit)continue;
        need(!(bit&seen)&&bool(r>>v),"fdinfo");seen|=bit;
        if(bit==1)need(v=="v3d","driver");
        else if(bit==2)p.id=num(v);
        else {need(bool(r>>unit)&&unit=="ns","unit");(bit==4?p.render:p.csd)=num(v);}
        need(!(r>>extra),"fdinfo tail");
    }
    need(seen==15&&p.id,"fdinfo incomplete");return p;
}
struct Ledger {
    map<U,Point> last;
    bool render=false,csd=false;
    void add(const string&fd,Point p){
        auto it=last.find(p.id);
        if(it!=last.end()){
            auto q=it->second;
            need(q.csd<=p.csd&&q.render<=p.render,"counter reversal");
            if(q.csd==p.csd&&q.render==p.render)return;
            render|=p.render>q.render;csd|=p.csd>q.csd;
        }
        printf("V3D us=%llu fd=%s client=%llu render_ns=%llu csd_ns=%llu\n",us(),fd.c_str(),p.id,p.render,p.csd);
        last[p.id]=p;
    }
};
struct Maps{
    map<pair<dev_t,ino_t>,string> pins;
    void pin(const string&p){struct stat s{};need(!stat(p.c_str(),&s)&&S_ISREG(s.st_mode),"pin");need(pins.emplace(make_pair(s.st_dev,s.st_ino),p).second,"alias");}
    bool check(const string&proc,bool report){
        ifstream f(proc+"maps");string l;auto req=pins;
        while(getline(f,l)){
            char mode[5]={};unsigned a,b;U ino;int pos=0;
            if(sscanf(l.c_str(),"%*s %4s %*s %x:%x %llu %n",mode,&a,&b,&ino,&pos)!=4||mode[2]!='x'||!ino)continue;
            auto k=make_pair(makedev(a,b),ino);
            if(!pins.count(k)){
                auto path=l.substr(pos);
                need(path.find("vulkan")==string::npos&&path.find("driver.so")==string::npos&&path.find("VkLayer")==string::npos,"other Vulkan library");
            }else req.erase(k);
        }
        if(!req.empty()||f.bad())return false;
        if(report)for(const auto& e:pins)printf("LIVE_MAP %s dev=%llu inode=%llu\n",e.second.c_str(),U(e.first.first),U(e.first.second));
        return true;
    }
};
void samplefds(const string&proc,Ledger&ledger){
    error_code ec;
    fs::directory_iterator end,it(proc+"fd",ec);
    for(;!ec&&it!=end;it.increment(ec)){
        string name=it->path().filename();struct stat s{},t{};
        if(stat(it->path().c_str(),&s)||!S_ISCHR(s.st_mode)||major(s.st_rdev)!=226)continue;
        need(minor(s.st_rdev)==128,"unexpected DRM node");
        ifstream f(proc+"fdinfo/"+name);
        if(!f)continue;
        string data((istreambuf_iterator<char>(f)),{});
        if(stat(it->path().c_str(),&t)||t.st_rdev!=s.st_rdev||t.st_ino!=s.st_ino)continue;
        istringstream in(data);ledger.add(name,parse(in));
    }
}
// Validate the expected writer format in the sandbox. Reconcile externally with libxml.
struct CaseCounts{unsigned render=0,csd=0,unsupported=0;};
CaseCounts check_cases(istream& list,istream& qpa,bool render,bool csd){
    string line,name,expected;
    unsigned total=0; bool begun=false,ended=false,xml=false,closed=false;
    CaseCounts seen;
    while(getline(qpa,line)){
        if(line.empty())continue;
        need(!ended,"trailing data");
        if(line=="#beginSession"){need(!begun,"duplicate session");begun=true;continue;}
        if(!begun){need(line.rfind("#sessionInfo ",0)==0,"header");continue;}
        if(line=="#endSession"){need(name.empty(),"unclosed");ended=true;continue;}
        if(line.rfind("#beginTestCaseResult ",0)==0){
            need(name.empty()&&bool(getline(list,expected)),"extra case");
            name=line.substr(21);
            need(name==expected&&!name.empty(),"wrong case");
            xml=false; closed=false; continue;
        }
        if(line=="#endTestCaseResult"){need(closed&&!name.empty(),"missing close");name.clear();++total;continue;}
        if(line.rfind("<TestCaseResult ",0)==0){
            need(!name.empty()&&!xml&&line.find("CasePath=\""+name+"\"")!=string::npos,"wrong XML");
            xml=true;continue;
        }
        if(line.find("<Result ")!=string::npos){
            need(xml&&!closed,"misplaced result");
            if(line.rfind(" <Result StatusCode=\"Pass\">",0)==0){
                if(name.find(".comp.")!=string::npos)++seen.csd;
                else ++seen.render;
            }else{
                need(line.rfind(" <Result StatusCode=\"NotSupported\">",0)==0,"CTS failure");
                ++seen.unsupported;
            }
            need(line.find("</Result>")!=string::npos&&bool(getline(qpa,line))&&line=="</TestCaseResult>","unclosed result");
            closed=true;continue;
        }
        need(line[0]!='#'||(name.empty()&&line=="#endTestsCasesTime"),"bad marker");
    }
    need(ended&&qpa.eof()&&!qpa.bad()&&!getline(list,expected)&&list.eof()&&!list.bad(),"incomplete");
    need((total==1||total==5)&&total==seen.render+seen.csd+seen.unsupported,"count");
    need((!seen.render||render)&&(!seen.csd||csd),"missing engine rise");
    return seen;
}
void fixture(){
    for(int scenario=0;scenario<9;++scenario){
        stringstream cases,q;
        q<<"#beginSession\n";
        for(int i=0;i<5;++i){
            string name=i==0?"dEQP-VK.comp.0":"dEQP-VK.frag."+to_string(i);
            cases<<name<<"\n";
            bool skip=scenario==3||(scenario==1&&!i)||(scenario==2&&i);
            string code=skip?"NotSupported":scenario==6?"Fail":"Pass";
            q<<"#beginTestCaseResult "<<name<<"\n<TestCaseResult CasePath=\""<<(scenario==7?"wrong":name)<<"\">\n <Result StatusCode=\""<<code<<"\">value</Result>\n</TestCaseResult>\n#endTestCaseResult\n";
        }
        if(scenario!=8)q<<"#endSession\n";
        bool success=false;
        try{
            auto counts=check_cases(cases,q,scenario!=2&&scenario!=3&&scenario!=4,scenario!=1&&scenario!=3&&scenario!=5);
            success=counts.unsupported==(scenario==0?0u:scenario==1?1u:scenario==2?4u:5u);
        }catch(const runtime_error&){}
        need(success==(scenario<4),"status control");
    }
    puts("STATUS_CONTROL_OK");
}
pid_t child=-1;
int main(int argc,char**argv)try{
    setvbuf(stdout,nullptr,_IOLBF,0);
    if(argc==2&&string(argv[1])=="--self"){
        string row="drm-driver: v3d\ndrm-client-id: 14\ndrm-engine-csd: 42 ns\ndrm-engine-render: 7 ns\n";
        istringstream good(row);Point p=parse(good);Ledger ledger;ledger.add("4",p);ledger.add("4",{17,50,60});
        need(!ledger.csd&&!ledger.render,"cross-client");
        ledger.add("4",{14,8,43});need(ledger.csd&&ledger.render,"no delta");
        int n=0;
        for(auto bad:{row+row,row.substr(0,20),row+"drm-engine-render: 8 us\n",string(""),string("drm-driver: v3d extra\n")})
            try{istringstream broken(bad);parse(broken);}catch(...){++n;}
        try{ledger.add("4",p);}catch(...){++n;}
        need(n==6,"negative");Maps m;m.pin("/proc/self/exe");need(m.check("/proc/self/",true),"self maps");
        fixture();puts("SELF_OK");return 0;
    }
    #ifdef OFFLINE_READER
    if(argc==5){ifstream a(argv[1]),b(argv[2]);auto z=check_cases(a,b,string(argv[3])=="1",string(argv[4])=="1");
        printf("COUNTS %u %u %u\n",z.render,z.csd,z.unsupported);return 0;}
    return 89;
#endif
    need(argc==8&&string(argv[1])=="/suite/device","args");
    need(getuid()==1000&&geteuid()==1000&&getgid()==1000,"uid");
    Maps maps;for(auto p:{"/suite/device","/suite/driver.so","/run/deps/libvulkan.so.1","/run/deps/libdisplay-info.so.2","/usr/lib/libdrm.so.2.131.0","/usr/lib/libexpat.so.1.11.2"})maps.pin(p);
    Health h;h.find();h.sample();Ledger ledger;
    U start=us(),next=start,scan=start;pid_t parent=getpid();child=fork();need(child>=0,"fork");
    if(!child){
        if(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=parent)_exit(125);
        execv(argv[1],argv+1);_exit(126);
    }
    string proc="/proc/"+to_string(child)+"/";printf("START pid=%d us=%llu\n",child,start);
    bool verified=false;int status=0;unsigned matches=0;
    for(;;){
        auto r=waitpid(child,&status,WNOHANG);if(r==child){child=-1;break;}need(r==0,"wait");
        U now=us();need(now-start<30000000,"deadline");
        if(now>=next){h.sample();next=now+50000;}
        if(now>=scan){verified=maps.check(proc,!matches);matches+=verified;scan=now+(verified?20000:2000);}
        if(verified)samplefds(proc,ledger);
        usleep(verified?500:1000);
    }
    auto elapsed=us()-start;h.sample();
    printf("END status=%d wall_us=%llu maps=%u fan_samples=%llu pwm=250 level=4 peak_mc=%llu min_cma_kib=%llu render_rise=%d csd_rise=%d\n",status,elapsed,matches,h.samples,h.peak,h.low,ledger.render,ledger.csd);
    need(WIFEXITED(status)&&!WEXITSTATUS(status)&&matches,"incomplete evidence");
    ifstream list("/suite/cases.txt"),qpa("/work/results.qpa");
    auto counters=check_cases(list,qpa,ledger.render,ledger.csd);
    need(counters.unsupported == 0,"required descriptor feature unavailable");
    printf("OBSERVED_CTS render_cases=%u compute_cases=%u unsupported=%u\n",counters.render,counters.csd,counters.unsupported);return 0;
}catch(const exception&e){
    if(child>0){kill(child,SIGKILL);waitpid(child,nullptr,0);}
    fprintf(stderr,"OBSERVER_STOP %s\n",e.what());return 78;
}
