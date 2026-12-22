#define main app_main
#include "launcher.cpp"
#undef main
int main(){
    umask(0077);
    S p=run+"/command-game.lock";
    auto refused=[](S s){try{lock(s);}catch(...){return true;}return false;};
    need(getuid()==1000 && !fs::exists(p),"fixture");
    need(refused(run+"/missing") && !fs::exists(run+"/missing"),"no bench creation");
    need(!chmod(run.c_str(),0755) && refused(p) && !fs::exists(p),"unsafe runtime directory");
    need(!chmod(run.c_str(),0700) && !symlink("unrelated",p.c_str()) && refused(p) && !fs::exists(run+"/unrelated"),"symlink");
    fs::rename(p,run+"/saved-link");
    auto child=fork();need(child>=0,"fork");
    if(!child){lock(p); _exit(0);}
    int s; need(waitpid(child,&s,0)==child && s==0,"first caller");
    struct stat a{},b{};
    need(!lstat(p.c_str(),&a) && S_ISREG(a.st_mode) && (a.st_mode&07777)==0600 && a.st_uid==1000,"mode");
    std::ofstream(p)<<"test";
    lock(p);
    need(refused(p) && first(p)=="test" && !lstat(p.c_str(),&b) && a.st_ino==b.st_ino,"duplicate or inode");
    std::cout<<"LOCK_FIRST_REUSE_BUSY_UNSAFE_LINK_OK\n";
}
