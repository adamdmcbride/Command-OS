#include <fcntl.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <stdexcept>
#include <cerrno>
#include <cstring>
#include <cstdlib>
namespace fs=std::filesystem;
using S=std::string;
using Args=std::vector<S>;
const S home="/home/steamos", run="/run/user/1000", display="/run/command-kde/kde02";
const S dir=run+"/command-gaming-session", unit="command-gaming-mode.service";
void need(bool ok,const S &message) { if(!ok) throw std::runtime_error(message); }
S env(const char *k) { auto p=getenv(k); return p?p:""; }
S first(const S &path) { std::ifstream in(path); S s; in>>s; return s; }
[[noreturn]] void execute(Args args) {
    std::vector<char*> v;
    for(auto &s:args) v.push_back(s.data());
    v.push_back(nullptr);
    execv(v[0],v.data());
    perror(v[0]); _exit(127);
}
S output(const Args &a) {
    int f[2]; need(pipe2(f,O_CLOEXEC)==0,"pipe");
    pid_t p=fork(); need(p>=0,"fork");
    if(!p){ if(dup2(f[1],1)<0) _exit(126); execute(a); }
    close(f[1]); S out; char b[512];
    for(;;){ ssize_t n=read(f[0],b,sizeof b);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) break;
        out.append(b,n);
    }
    close(f[0]); int status=0; pid_t r;
    do r=waitpid(p,&status,0); while(r<0 && errno==EINTR);
    need(r==p && status==0,"failed "+a.front());
    if(!out.empty() && out.back()=='\n') out.pop_back();
    return out;
}
void digest(const S &file,const S &sha) {
    need(output({"/usr/bin/sha256sum",file})==sha+"  "+file,"hash mismatch "+file);
}
void payload() {
    digest("payload.sha","c7b414078189bcdcbc142ea0a327e5542cd18a36b2ef0748aaaac02ca5a22bdc");
    output({"/usr/bin/sha256sum","--strict","--quiet","-c","payload.sha"});
    const S link="valve/bin/steam-runtime-launcher-service";
    need(fs::read_symlink(link)=="../libexec/steam-runtime-tools-0/aarch64-linux-gnu-srt-launcher-service","launcher link");
    for(S p: Args{link,"gamescope","valve/bin/steam-runtime-launch-client","valve/libexec/steam-runtime-tools-0/aarch64-linux-gnu-exec"})
        need(access(p.c_str(),X_OK)==0,"executable "+p);
    std::ifstream pins("payload.sha"); S hash,path;
    while(pins>>hash>>path) need(!fs::is_symlink(path) && fs::is_regular_file(path),"payload file");
    for(auto &p:fs::recursive_directory_iterator(".")){
        need(!p.is_symlink() || p.path()==fs::path(".")/link,"unexpected link");
        if(p.is_regular_file() && p.path().extension()==".lua"){
            std::ifstream list("payload.sha"); bool found=false;
            while(list>>hash>>path) if(p.path()==fs::path(".")/path) found=true;
            need(found,"unknown script");
        }
    }
}
S kwin() {
    int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
    sockaddr_un sa{}; sa.sun_family=AF_UNIX; display.copy(sa.sun_path,sizeof(sa.sun_path)-1);
    need(fd>=0 && connect(fd,(sockaddr*)&sa,sizeof(sa))==0,"KDE Wayland unavailable");
    ucred peer{}; socklen_t n=sizeof(peer);
    need(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&n)==0 && peer.uid==1000,"KDE peer");
    close(fd); S pid=std::to_string(peer.pid);
    need(first("/proc/"+pid+"/comm")=="kwin_wayland","KWin peer name");
    std::ifstream status("/proc/"+pid+"/status"); S line,parent;
    while(std::getline(status,line)) if(line.rfind("PPid:\t",0)==0) parent=line.substr(6);
    need(!parent.empty() && parent!="0" && parent==output({"/usr/bin/systemctl","show","command-kde-console.service","-p","MainPID","--value"}),"KWin session owner");
    return pid;
}
void seat() {
    need(first("/sys/class/tty/tty0/active")=="tty1" && first("/sys/class/drm/card2-HDMI-A-2/status")=="connected","HDMI seat");
    need(first("/proc/sys/kernel/osrelease")=="7.4.0-rc6-command-pi5-r26","kernel");
    need(!fs::exists("/run/command-trial-returning") && !fs::exists(home+"/.bench-priority") &&
         !fs::exists(home+"/.local/state/command-os/show-game-once") && !fs::exists(home+"/.config/gamescope/scripts"),"conflict");
    need(output({"/usr/bin/systemctl","show","command-trial-return.timer","-p","ActiveState","--value"})=="inactive","unconfirmed boot");
    output({"/usr/bin/systemctl","is-active","--quiet","command-kde-console.service"});
    S sid=output({"/usr/bin/loginctl","show-seat","seat0","-p","ActiveSession","--value"});
    need(!sid.empty(),"no session");
    auto prop=[&](S key){return output({"/usr/bin/loginctl","show-session",sid,"-p",key,"--value"});};
    need(prop("User")=="1000" && prop("LockedHint")=="no" && prop("VTNr")=="1" && prop("Type")=="wayland","session locked or wrong seat");
    digest("/usr/local/bin/command-os-graphics","a11fcebed2cfb054c7ec44ddb074b6bda58b3e8b4f8ad9d5ba08dc6c4fda588e");
    digest("/opt/command-os/mesa-command/lib/libvulkan_broadcom.so","a69ef736e7f31d05d6d7d72cc2f54cc1aefb297dfa67f30d8bac927d49094ad2");
    need(access("/usr/bin/steam",X_OK)==0 && access((home+"/.steam/root/steamrtarm64/steam").c_str(),X_OK)==0,"Steam unavailable");
}
void lock(const S &path) {
    bool runtime = path==run+"/command-game.lock";
    if(runtime){
        struct stat st{};
        need(!lstat(run.c_str(),&st) && S_ISDIR(st.st_mode) && st.st_uid==1000 && (st.st_mode&07777)==0700,"runtime ownership");
    }
    int f=open(path.c_str(),O_RDWR|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK|(runtime?O_CREAT:0),0600); struct stat a{},b{};
    need(f>=0 && !fstat(f,&a) && S_ISREG(a.st_mode) && a.st_uid==1000 && a.st_nlink==1 &&
         !flock(f,LOCK_EX|LOCK_NB) && !lstat(path.c_str(),&b) && a.st_dev==b.st_dev && a.st_ino==b.st_ino,"occupied or invalid "+path);
    // Main service owns both descriptors for the entire supervised run.
}
void idle() {
    for(auto &p:fs::directory_iterator("/proc")){
        S id=p.path().filename();
        if(id.find_first_not_of("0123456789")!=S::npos) continue;
        S s=first(p.path()/"comm");
        need(s!="steam" && s!="steamwebhelper" && s!="gamescope" && s!="gamescopereaper" && s!="aarch64-linux-g" && s!="steam-runtime-l","Steam or Gamescope is already running");
    }
}
int main(int argc,char **argv) try {
    umask(0077);
    S exe=fs::read_symlink("/proc/self/exe"), base=fs::path(exe).parent_path();
    fs::current_path(base);
    S op=argc>1?argv[1]:"";
    if(argc==2 && op=="--self-test"){payload();std::cout<<"PAYLOAD_OK\n";return 0;}
    need(getuid()==1000 && geteuid()==1000 && env("HOME")==home && base==home+"/.local/share/command-gaming-mode","wrong user or location");
    bool worker=argc==3 && (op=="--worker" || op=="--probe");
    bool dry=op=="--check-desktop" || op=="--probe";
    need(worker || argc==1 || (argc==2 && op=="--check-desktop"),"unexpected arguments");
    S pid=kwin();
    if(!worker){
        struct stat old{};
        need(lstat(dir.c_str(),&old)<0 && errno==ENOENT,"session directory exists");
        need(!fs::is_symlink(base),"unexpected application link");
        S way=env("WAYLAND_DISPLAY");
        need((way==display || (way=="kde02" && env("XDG_RUNTIME_DIR")=="/run/command-kde")) && env("XDG_SESSION_TYPE")=="wayland","not the KDE display");
        S address=env("DBUS_SESSION_BUS_ADDRESS"); need(!address.empty(),"missing desktop bus");
        need(output({"/usr/bin/busctl","--address="+address,"--timeout=3","call","org.freedesktop.DBus","/org/freedesktop/DBus","org.freedesktop.DBus","GetConnectionUnixProcessID","s","org.kde.KWin"})=="u "+pid,"wrong desktop bus");
        need(!setenv("XDG_RUNTIME_DIR",run.c_str(),1) && !setenv("DBUS_SESSION_BUS_ADDRESS",("unix:path="+run+"/bus").c_str(),1),"user bus");
        execute({"/usr/bin/systemd-run","--user","--collect","--wait","--unit="+unit,
            "-p","Type=exec","-p","UMask=0077","-p","LimitCORE=0","-p","Restart=no",
            "-p","RuntimeDirectory=command-gaming-session","-p","RuntimeDirectoryMode=0700",
            "-p","KillMode=control-group","-p","TimeoutStopSec=30s","--working-directory="+base,
            exe,dry?"--probe":"--worker",pid});
    }
    need(env("RUNTIME_DIRECTORY")==dir && pid==argv[2] && !env("INVOCATION_ID").empty(),"stale session");
    if(!dry){lock(home+"/.bench-queue.lock");lock(run+"/command-game.lock");}
    payload();seat();idle();
    for(S s: {"/runtime","/tmp","/tmp/.X11-unix"}) need(!mkdir((dir+s).c_str(),0700),"private directory");
    need(!chmod((dir+"/tmp/.X11-unix").c_str(),01777),"X11 permissions");
    S prefix=base+"/valve";
    Args a={"/usr/bin/env","-u","DISPLAY","-u","XAUTHORITY","-u","DBUS_SESSION_BUS_ADDRESS","PATH=/usr/bin:/bin",
      "XDG_RUNTIME_DIR="+dir+"/runtime","WAYLAND_DISPLAY="+display,"XDG_SESSION_TYPE=wayland","PIPEWIRE_RUNTIME_DIR="+run,
      "PULSE_SERVER=unix:"+run+"/pulse/native","GAMESCOPE_SCRIPT_PATH="+base+"/scripts","V3D_DEBUG=disable_tfu",
      "/usr/local/bin/command-os-graphics","--","bwrap","--die-with-parent","--dev-bind","/","/","--bind",dir+"/tmp","/tmp",
      "--ro-bind",base,base,"--","dbus-run-session","--"};
    if(!dry) a.insert(a.end(),{base+"/gamescope","--backend","wayland","-f","-W","1920","-H","1080","-w","1280","-h","720","-e","--"});
    a.insert(a.end(),{"/usr/bin/env","PATH="+prefix+"/bin:/usr/bin:/bin"});
    if(dry) a.insert(a.end(),{"steam-runtime-launcher-service","--alongside-steam","--","steam-runtime-launch-client","--alongside-steam","--","/usr/bin/echo","GAMING_DRY_OK"});
    else {
        const S check="/usr/local/bin/command-steam-check";
        if(!access(check.c_str(),X_OK)) a.insert(a.end(),{check,"launch"});
        a.insert(a.end(),{"/usr/bin/steam","-gamepadui"});
    }
    need(kwin()==pid,"KWin changed");
    if(dry) need(output(a)=="GAMING_DRY_OK","failed service probe");
    else {
        pid_t child=fork(); need(child>=0,"fork");
        if(!child) execute(a);
        int rc=0; pid_t r; do r=waitpid(child,&rc,0); while(r<0 && errno==EINTR);
        need(r==child && rc==0,"Gaming Mode exited with an error");
    }
    if(dry) std::cout<<"GAMING_PROBE_EXIT_OK"<<std::endl;
    return 0;
} catch(const std::exception &e){std::cerr<<"Gaming Mode: "<<e.what()<<'\n';return 1;}
