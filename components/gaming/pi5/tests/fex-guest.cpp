#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <cstring>
#include <unistd.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/reboot.h>
#include <sys/wait.h>
#include <signal.h>
int main() {
    if(getpid()!=1) return 1;
    setvbuf(stdout,nullptr,_IONBF,0);
    for (auto dir : {"/dev","/proc","/sys","/tmp","/home","/run","/guest"}) mkdir(dir,0755);
    if(mount("devtmpfs","/dev","devtmpfs",0,nullptr) ||
        mount("proc","/proc","proc",0,nullptr) || mount("sysfs","/sys","sysfs",0,nullptr)) perror("mount");
    mkdir("/dev/shm",01777);
    mount("tmpfs","/dev/shm","tmpfs",0,"mode=1777");
    chmod("/tmp",01777);
    for (auto dir : {"/home","/run"}) {
        if(chown(dir,1000,1000) || chmod(dir,0700)) perror("own");
    }
    pid_t c=fork();
    if(!c) {
        if (setgid(1000) || setuid(1000) || chdir("/home")) _exit(111);
        setenv("PATH","/usr/bin:/bin",1);
        setenv("HOME","/home",1);
        setenv("XDG_RUNTIME_DIR","/run",1);
        setenv("FEX_ROOTFS","/guest",1);
        execl("/command-fex-compat","/command-fex-compat","--","/usr/bin/FEX","/exit37-linux-amd64",nullptr);
        _exit(121);
    }
    int s=0;
    bool ok=false;
    for (int i=0;c>0 && i<300;i++) {
        if(waitpid(c,&s,WNOHANG)==c) {ok=WIFEXITED(s) && WEXITSTATUS(s)==37;break;}
        usleep(100000);
    }
    printf("COMPAT_FEX_%s status=%d\n",ok?"PASS":"FAIL",s);
    reboot(RB_POWER_OFF);
    return 1;
}
