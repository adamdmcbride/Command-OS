// Command OS VM qualification. Only run during an explicitly requested test.
#include <unistd.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <elf.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <fcntl.h>
using namespace std;
const string mountpoint="/opt/commandos/omarchy/root";
bool overall=true;
void check(const char *name,bool ok){
    cout<<"COMMAND "<<(ok?"PASS ":"FAIL ")<<name<<endl;overall &=ok;
}
string line(string path){
    string s;getline(ifstream(path),s);return s;
}
bool x64(string p){
    Elf64_Ehdr e{};
    return ifstream(p,ios::binary).read(reinterpret_cast<char*>(&e),sizeof e)
        && !memcmp(e.e_ident,ELFMAG,SELFMAG) && e.e_ident[EI_CLASS]==ELFCLASS64 && e.e_machine==EM_X86_64;
}
bool run(const vector<const char*>& args){
    pid_t child=fork();
    if(child<0)return false;
    if(child==0){alarm(70);execv(args[0],const_cast<char*const*>(args.data()));_exit(127);}
    int result=0;
    return waitpid(child,&result,0)==child && WIFEXITED(result) && WEXITSTATUS(result)==0;
}
int main(){
    if(line("/proc/cmdline").find("command.vmtest=1")==string::npos)return 64;
    struct utsname info{};
    check("x86_64",uname(&info)==0&&!strcmp(info.machine,"x86_64"));
    cout<<"COMMAND Linux "<<info.release<<endl;
    check("UEFI",access("/sys/firmware/efi",R_OK)==0);
    check("systemd",line("/proc/1/comm")=="systemd");
    check("Command OS",line("/etc/command-intel-release")=="Command OS Intel VM");
    check("SteamOS",x64("/usr/bin/pacman") && run({"/usr/bin/pacman","-Q","systemd","mesa",nullptr}));
    check("desktop payload",x64(mountpoint+"/usr/bin/Hyprland")&&x64(mountpoint+"/usr/bin/bwrap"));
    check("Omarchy shell",access((mountpoint+"/usr/share/omarchy/shell/shell.qml").c_str(),R_OK)==0);
    check("Hyprland executes",run({"/usr/bin/chroot",mountpoint.c_str(),"/usr/bin/Hyprland","--version",nullptr}));
    check("desktop launcher",run({"/usr/bin/bash","-n","/usr/bin/command-omarchy-session",nullptr}));
    check("x86 loader",x64(mountpoint+"/usr/lib/ld-linux-x86-64.so.2"));
    check("root write",bool(ofstream("/var/lib/command-os/boot-test")<<"pass\n"));
    run({"/usr/bin/systemctl","--failed","--no-pager",nullptr});
    cout<<"COMMAND VM "<<(overall?"PASS":"FAIL")<<endl;
    sync();
    return overall?0:1;
}
