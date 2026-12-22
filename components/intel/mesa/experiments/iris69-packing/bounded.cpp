#include <algorithm>
#include <chrono>
#include <csignal>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace std::chrono_literals;
long field(const char *file,const char *key){
 std::ifstream f(file);std::string s;
 while(f>>s){if(s==key){long n;return f>>n?n:-1;}std::getline(f,s);}return -1;
}
long available(){return field("/proc/meminfo","MemAvailable:");}
int main(int argc,char **argv){
 if(argc<2||getuid()==0)return 64;
 auto before=field("/proc/vmstat","oom_kill");
 long minimum=available();
 if(before<0||minimum<2097152){std::cerr<<"preflight refused availableKiB="<<minimum<<'\n';return 80;}
 std::string scope;std::getline(std::ifstream("/proc/self/cgroup"),scope);
 if(scope.find("0::/")!=0)return 65;
 auto file="/sys/fs/cgroup"+scope.substr(3);
 long max=-1,swap=-1;
 std::ifstream(file+"/memory.max")>>max;
 std::ifstream(file+"/memory.swap.max")>>swap;
 if(max<1||max>1879048192||swap!=0)return 66;
 // Leave the existing 2 GiB reserve plus 192 MiB beyond the full scope.
 if(minimum<2097152+196608+(max+1023)/1024){
   std::cerr<<"insufficient memory availableKiB="<<minimum<<'\n';return 80;
 }
 auto parent=getpid();auto child=fork(); if(child<0)return 67;
 if(!child){
   if(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=parent)return 68;
   std::ofstream score("/proc/self/oom_score_adj");
   if(!(score<<900<<std::endl))return 69;
   score.close();
   execvp(argv[1],argv+1);_exit(127);
 }
 std::ofstream out("residency.tsv");
 if(!out){kill(child,SIGKILL);return 71;}
 out<<"sample available_KiB current anon file shmem kernel\n";
 unsigned samples=0;
 bool stop=false;int status=0;long peak=0;
 for(;;){
   auto got=waitpid(child,&status,WNOHANG);
   if(got==child)break;
   if(got<0&&errno!=EINTR)return 70;
   long used=-1;std::ifstream(file+"/memory.current")>>used;
   minimum=std::min(minimum,available());peak=std::max(peak,used);
   if((samples++%4)==0){
     auto stat=(file+"/memory.stat");
     out<<samples<<' '<<available()<<' '<<used;
     for(auto k:{"anon","file","shmem","kernel"})out<<' '<<field(stat.c_str(),k);
     out<<std::endl;
   }
   if(minimum<2097152 || used<0 || used>max-67108864 || field("/proc/vmstat","oom_kill")!=before){
     stop=true;kill(child,SIGKILL);while(waitpid(child,&status,0)<0 && errno==EINTR){} break;
   }
   std::this_thread::sleep_for(25ms);
 }
 auto after=field("/proc/vmstat","oom_kill");
 std::cerr<<"minimum_available_KiB="<<minimum<<" scope_peak_bytes="<<peak<<" oom="<<before<<","<<after<<" stopped="<<stop<<" status="<<status<<std::endl;
 return stop||after!=before?81:WIFEXITED(status)?WEXITSTATUS(status):82;
}
