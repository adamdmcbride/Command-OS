// Command OS, Intel MacBookPro11,1. Only raise the SMC minimum while a
// benchmark holds a shared lock. Never disable automatic control.
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <csignal>
#include <cerrno>
#include <cstdio>
#include <string>
#include <fstream>
#include <filesystem>
#include <chrono>
#include <thread>
#include <stdexcept>
namespace fs=std::filesystem;
using namespace std::chrono_literals;
static volatile sig_atomic_t stopping=0;
static void stop(int) {stopping=1;}
static int number(const fs::path &p) {
    int n; return std::ifstream(p)>>n?n:-1;
}
static std::string word(const fs::path &p) {
    std::string s; std::ifstream(p)>>s;return s;
}
struct Fan {
    fs::path dir;
    bool eligible()const {
        return number(dir/"fan1_max")==6199 && number(dir/"pwm1_enable")==2 &&
               word(dir/"name")=="applesmc" && !fs::exists(dir/"fan2_input");
    }
    bool write_floor(int rpm)const {
        const auto p=dir/"fan1_min";
        if((rpm!=1299 && rpm!=6199)||!eligible())return false;
        int fd=open(p.c_str(),O_WRONLY|O_CLOEXEC|O_NOFOLLOW|O_TRUNC);
        if(fd<0)return false;
        std::string v=std::to_string(rpm)+"\n";
        auto n=write(fd,v.data(),v.size());close(fd);
        return n==ssize_t(v.size()) && number(p)==rpm;
    }
    bool changed=false;
    bool adjust(bool request) {
        int floor=number(dir/"fan1_min");
        if(!eligible() || (floor!=1299&&floor!=6199))return false;
        if(request){
            if(!changed && floor!=1299)return false;
            if(floor==1299) {
                changed=true;
                if(!write_floor(6199))return false;
                std::puts("Command cooling requested 6199 RPM");
            }
        } else if(changed) {
            if(floor!=1299 && !write_floor(1299))return false;
            changed=false;
            std::puts("Command cooling restored automatic 1299 RPM minimum");
        }
        return true;
    }
    ~Fan(){ if(changed)try{adjust(false);}catch(...){} }
};
static bool requested(int fd) {
    if(flock(fd,LOCK_EX|LOCK_NB)==0){flock(fd,LOCK_UN);return false;}
    return errno==EWOULDBLOCK;
}
#ifdef TESTING
int main() {
    const fs::path d="fan-fixture";
    if(!fs::create_directory(d))return 2;
    std::ofstream(d/"name")<<"applesmc";
    std::ofstream(d/"fan1_max")<<6199;
    std::ofstream(d/"fan1_min")<<1299;
    std::ofstream(d/"pwm1_enable")<<2;
    int a=open("lock-fixture",O_CREAT|O_EXCL|O_RDWR,0600),b=open("lock-fixture",O_RDONLY);
    if(a<0||b<0||requested(a)||flock(b,LOCK_SH)||!requested(a))return 3;
    Fan f{d};
    if(!f.adjust(requested(a))||number(d/"fan1_min")!=6199||!f.adjust(true))return 4;
    close(b);
    if(!f.adjust(requested(a))||number(d/"fan1_min")!=1299)return 5;
    std::ofstream(d/"pwm1_enable")<<1;
    if(f.adjust(true))return 6;
    std::ofstream(d/"pwm1_enable")<<2;
    std::ofstream(d/"fan1_min")<<1800;
    if(f.adjust(true)||number(d/"fan1_min")!=1800)return 7;
    std::ofstream(d/"fan1_min")<<1299;
    {Fan g{d};if(!g.adjust(true))return 8;}
    if(number(d/"fan1_min")!=1299)return 9;
    stop(0);
    std::puts("PASS lock, maximum, repeated request, release, manual mode refusal, unexpected floor refusal, exit restore");
}
#else
int main() try {
    setvbuf(stdout,nullptr,_IONBF,0);
    if(geteuid()!=0)return 2;
    if(word("/sys/class/dmi/id/product_name")!="MacBookPro11,1"){
        std::puts("Command cooling inactive on non-target system");return 0;
    }
    std::signal(SIGTERM,stop);std::signal(SIGINT,stop);
    fs::path path;
    for(auto &d:fs::directory_iterator("/sys/class/hwmon"))
        if(word(d.path()/"name")=="applesmc"){if(!path.empty())return 3;path=d.path();}
    if(path.empty())return 4;
    Fan fan{path};
    if(!fan.eligible())return 5;
    int lock=open("/run/command-cooling.request",O_RDONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0400);
    struct stat st{};
    if(lock<0||fstat(lock,&st)||st.st_uid!=0||!S_ISREG(st.st_mode)||st.st_nlink!=1||
       fchown(lock,0,1000)||fchmod(lock,0440))return 6;
    std::puts("Command cooling ready for benchmark lock");
    while(!stopping) {
        bool want=requested(lock) && number("/sys/class/power_supply/ADP1/online")==1;
        if(!fan.adjust(want))return 7;
        std::this_thread::sleep_for(500ms);
    }
    return fan.adjust(false)?0:8;
} catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 9;}
#endif
