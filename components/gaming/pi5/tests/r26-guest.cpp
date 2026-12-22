#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/prctl.h>
#include <sys/reboot.h>
#include <sys/wait.h>
#include <unistd.h>
#include <pthread.h>

constexpr int ctl = 0x46455849;
constexpr char wrapper[] = "/command-fex-compat";
bool inherited() {
    if (getuid()!=1000 || geteuid()!=1000 || prctl(PR_GET_NO_NEW_PRIVS,0UL,0UL,0UL,0UL)!=1) return false;
    for (unsigned long flags=0; flags<=7; flags++) {
        if (prctl(ctl,flags,0UL,0UL,0UL)!=-1 || errno!=EINVAL) return false;
    }
    return prctl(PR_GET_DUMPABLE,0UL,0UL,0UL,0UL)>=0;
}
void* probe(void*) {
    return inherited()?nullptr:reinterpret_cast<void*>(1);
}
int child() {
    if (!inherited()) return 11;
    pthread_t t{};
    void* result = nullptr;
    if (pthread_create(&t,nullptr,probe,nullptr) || pthread_join(t,&result) || result) return 12;
    pid_t c = fork();
    if (c<0) return 13;
    if (!c) {execl(wrapper,wrapper,"--check-inherited",nullptr);_exit(14);}
    int s;
    if (waitpid(c,&s,0)!=c || !WIFEXITED(s) || WEXITSTATUS(s)) return 15;
    return 0;
}
bool run(int test, int status) {
    pid_t c=fork();
    if (c<0) return false;
    if (!c) {
        if (test!=1 && (setgid(1000)||setuid(1000))) _exit(21);
        if (prctl(ctl,0UL,0UL,0UL,0UL)!=0) _exit(22);
        switch(test) {
            case 1: case 2: execl(wrapper,wrapper,"--self-test",nullptr);break;
            case 3: execl(wrapper,wrapper,"--check-inherited",nullptr);break;
            case 4: execl(wrapper,wrapper,"--","relative",nullptr);break;
            case 5: execl(wrapper,wrapper,"--","/missing",nullptr);break;
            case 6: execl(wrapper,wrapper,"--","/init","child","space kept",nullptr);break;
            case 7: execl(wrapper,wrapper,"--",wrapper,"--self-test",nullptr);break;
        }
        _exit(23);
    }
    int s = 0;
    if (waitpid(c,&s,0)!=c || !WIFEXITED(s)) return false;
    printf("COMPAT_CASE %d exit=%d expected=%d\n",test,WEXITSTATUS(s),status);
    return WEXITSTATUS(s)==status;
}
int main(int argc,char** argv) {
    if (getpid()!=1)
        return argc==3 && !strcmp(argv[1],"child") && !strcmp(argv[2],"space kept") ? child() : 24;
    setvbuf(stdout,nullptr,_IONBF,0);
    int expected[]={0,78,0,78,64,126,0,78};
    bool ok=true;
    for(int i=1;i<=7;i++) ok=run(i,expected[i]) && ok;
    if(prctl(ctl,0UL,0UL,0UL,0UL)!=0) ok=false;
    puts(ok?"FEX_COMPAT_TESTS_PASS":"FEX_COMPAT_TESTS_FAIL");
    reboot(RB_POWER_OFF);
    return 1;
}
