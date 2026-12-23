// Linux ARM64, disposable outer namespace. Caller pins the interpreter and fixture.
#include <sys/sysmacros.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <set>
#include <charconv>

using std::string;
using std::vector;
static pid_t child=-1;
[[noreturn]] static void fail(int line) {
    std::fprintf(stderr,"LIST_REFUSED line=%d errno=%d\n",line,errno);
    if(child>0){kill(child,SIGKILL);while(waitpid(child,nullptr,0)<0 && errno==EINTR){}}
    std::exit(2);
}
#define CHECK(x) do { if(!(x)) fail(__LINE__); } while(0)

static unsigned long long mapping(pid_t pid,const struct stat& st) {
    string path="/proc/"+std::to_string(pid)+"/maps";
    for(int i=0;i<2000;i++){
        std::ifstream maps(path);
        CHECK(maps.good());
        string line;
        unsigned long long base=0;
        while(std::getline(maps,line)){
            unsigned maj=0,min=0;
            unsigned long long start=0,end=0,offset=0,inode=0;
            char perms[5]{};
            CHECK(std::sscanf(line.c_str(),"%llx-%llx %4s %llx %x:%x %llu",
                  &start,&end,perms,&offset,&maj,&min,&inode)==7);
            if(offset==0 && makedev(maj,min)==st.st_dev && inode==st.st_ino){
                CHECK(!base && start && start<end);
                base=start;
            }
        }
        CHECK(maps.eof());
        if(base) return base;
        usleep(1000);
    }
    fail(__LINE__);
}
int main(int argc,char **argv) {
    CHECK(argc==2 && argv[1][0]=='/' && geteuid()==0);
    const char *device="/run/command-cl31/device";
    struct stat st{};
    CHECK(!lstat("box/run/command-cl31/device",&st) && S_ISREG(st.st_mode));
    vector<string> reference;
    for(int mode=0;mode<=2;mode++){
        int blanks=0;
        for(int trial=0;trial<16;trial++){
            int p[2];
            CHECK(!pipe(p) && p[0]>2 && p[1]>2);
            int cap=fcntl(p[1],F_GETPIPE_SZ);
            CHECK(cap>0 && cap<=16777216);
            string fill(cap,'#');
            CHECK(write(p[1],fill.data(),fill.size())==cap);
            std::fflush(stdout);
            child=fork();
            CHECK(child>=0);
            if(!child){
                close(p[0]);
                if(dup2(p[1],STDOUT_FILENO)<0) _exit(111);
                close(p[1]);
                if(chroot("box") || chdir("/") || clearenv()) _exit(112);
                if(mode && setenv("LD_TRACE_LOADED_OBJECTS",mode==1?"1":"2",1)) _exit(113);
                char opt[]="--list";
                char *args[]={argv[1],opt,const_cast<char*>(device),nullptr};
                execv(args[0],args);
                _exit(114);
            }
            close(p[1]);
            auto base=mapping(child,st);
            string data;
            for(;;){
                pollfd fd{p[0],POLLIN,0};
                CHECK(poll(&fd,1,3000)==1);
                char buf[8192];
                ssize_t got=read(p[0],buf,sizeof buf);
                CHECK(got>=0);
                if(!got) break;
                data.append(buf,static_cast<size_t>(got));
                CHECK(data.size()<=fill.size()+65536);
            }
            close(p[0]);
            int status=0;
            CHECK(waitpid(child,&status,0)==child);
            child=-1;
            CHECK(data.compare(0,fill.size(),fill)==0);
            data.erase(0,fill.size());
            if(trial==0) {
                std::printf("RAW_BEGIN mode=%d map=0x%016llx bytes=%zu\n",mode,base,data.size());
                std::fwrite(data.data(),1,data.size(),stdout);
                std::puts("RAW_END");
            }
            CHECK(WIFEXITED(status) && WEXITSTATUS(status)==0);
            vector<string> names;
            std::set<unsigned long long> addresses;
            bool blank=false;
            for(size_t at=0;at<data.size();){
                auto end=data.find('\n',at);
                CHECK(end!=string::npos && data[at]=='\t');
                const string row=data.substr(at+1,end-at-1);
                at=end+1;
                auto cut=row.rfind(" (0x");
                CHECK(cut!=string::npos && row.size()-cut==21 && row.back()==')');
                unsigned long long addr=0;
                auto last=row.data()+row.size()-1;
                auto res=std::from_chars(row.data()+cut+4,last,addr,16);
                CHECK(res.ec==std::errc{} && res.ptr==last && addr && addresses.insert(addr).second);
                string name=row.substr(0,cut);
                if(name.empty()){
                    CHECK(names.empty() && !blank && addr==base);
                    blank=true;
                } else {
                    CHECK(addr!=base && name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._/+ =>-")==string::npos);
                    CHECK(name=="linux-vdso.so.1" || name[0]=='/' || name.find(" => /")!=string::npos);
                    names.push_back(name);
                }
            }
            std::printf("LIST mode=%d trial=%d named=%zu blank=%d matched=%d\n",mode,trial,names.size(),int(blank),int(blank));
            CHECK(names.size()==7 && (std::set<string>(names.begin(),names.end()).size()==7));
            if(reference.empty()) reference=names;
            CHECK(names==reference);
            CHECK(mode==0 || blank==(mode==2));
            blanks+=int(blank);
        }
        std::printf("LIST_PASS mode=%d runs=16 named=7 blank=%d\n",mode,blanks);
    }
}
