// Command OS Intel desktop integration. Called from the existing Omarchy bindings.
//   switch steam|gaming|desktop   Steam or Big Picture on Omarchy's Steam workspace, and back
//   switch gaming-800p            fresh Big Picture in a 1280x800 nested Gamescope
//   switch kde|omarchy            put the other full desktop on tty1 (the shared desktop switch)
//   switch gaming-mode            full-screen Gaming Mode on tty2; the desktop keeps running
//   switch back                   leave Gaming Mode for the desktop it was opened from
//   launch modes                  open the seat user's host launcher on this Wayland display
//   ready                         Omarchy's readiness callback
// The desktop switch is components/gaming/pi5/sessions/switch, installed from the boot file
// under /run/command-os (components/intel/macbookpro11/run). Its units take the request; polkit
// lets the desk account start only those.
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <fstream>
#include <iostream>
#include <filesystem>
#include <stdexcept>
#include <algorithm>
#include "desktop-graphics.hpp"
using namespace std;
namespace fs=std::filesystem;
const string graphics="/opt/command-os/graphics";
string env(const char *key) { auto value=getenv(key);return value?value:""; }
void check(bool ok,const char *why){if(!ok)throw runtime_error(why);}
vector<string> desktop_graphics(bool callback) {
    return intel::desktop_graphics(env("VK_DRIVER_FILES"),env("VK_ICD_FILENAMES"),
        callback?env("COMMAND_INTEL_DESKTOP_ICD"):"",[](const string& file) {
            // Host root can be unmapped inside the unprivileged capsule.
            struct stat st{},opt{};
            if(stat("/opt/command-os",&opt) || stat(file.c_str(),&st) ||
               !S_ISREG(st.st_mode) || st.st_uid!=opt.st_uid || st.st_uid==getuid() ||
               (st.st_mode&0022) || access(file.c_str(),R_OK))return false;
            if(file.ends_with(".json"))return st.st_size>0;
            ifstream library(file,ios::binary);
            return intel::driver_abi(library,file.find("/lib64/")!=string::npos);
        });
}
bool owned(const string &path,mode_t type) {
    struct stat st{};
    return !lstat(path.c_str(),&st)&&st.st_uid==getuid()&&(st.st_mode&S_IFMT)==type;
}
int run(vector<string> args,int output=-1) {
    vector<char*> argv;for(auto& s:args)argv.push_back(s.data());argv.push_back(nullptr);
    pid_t child=fork();
    check(child>=0,"fork");
    if(!child){
        if(output>=0&&(dup2(output,1)<0||dup2(output,2)<0))_exit(126);
        execv(argv[0],argv.data());_exit(127);
    }
    int result=0;
    while(waitpid(child,&result,0)<0)if(errno!=EINTR)throw runtime_error("waitpid");
    return WIFEXITED(result)?WEXITSTATUS(result):125;
}
bool digits(const string& v){return !v.empty()&&v.size()<10&&v.find_first_not_of("0123456789")==string::npos;}
// The desktop and its host Steam process share /proc. A stale Steam profile
// on disk does not mean that a client can receive a Big Picture URI.
bool steam_running(){
    for(const auto& entry:fs::directory_iterator("/proc")){
        auto path=entry.path();
        if(!digits(path.filename().string())||!owned(path.string(),S_IFDIR))continue;
        string name;
        if(getline(ifstream(path/"comm"),name)&&name=="steam")return true;
    }
    return false;
}
string workspace() {
    auto file=popen("/usr/bin/hyprctl -j activeworkspace","r");
    check(file,"hyprctl");
    char buf[2048]{};string data;
    while(fgets(buf,sizeof buf,file))data+=buf;
    check(pclose(file)==0,"workspace query");
    auto pos=data.find("\"id\"");
    check(pos!=string::npos,"no workspace id");
    pos=data.find(':',pos);check(pos!=string::npos,"id format");
    pos=data.find_first_not_of(" \t\r\n",pos+1);
    check(pos!=string::npos,"empty id");
    return data.substr(pos,data.find_first_of(", \n\r}",pos)-pos);
}
int focus(string target){
    check(target=="name:steam"||digits(target),"workspace");
    return run({"/usr/bin/hyprctl","dispatch","hl.dsp.focus({ workspace = \""+target+"\" })"});
}
// The shared switch is installed when its script is, on the Mac from the boot file under /run.
bool installed(const char* name){
    for(string dir:{"/run/command-os/lib/","/usr/local/lib/command-os/"})
        if(!access((dir+name).c_str(),X_OK))return true;
    return false;
}
// kde, omarchy, gaming-mode and back need no Omarchy seat: they also run from KDE.
int desktop_switch(const string& mode){
    check(getuid()!=0,"run as the desktop user");
    check(installed("switch-desktop"),"the desktop switch is not installed");
    string to=mode=="gaming-mode"?"gaming":mode;
    if(to=="gaming")check(installed("command-gaming-session"),"Gaming Mode is not installed");
    return run({"/usr/bin/systemctl","start","--no-block","command-desktop-switch@"+to+".service"});
}
int main(int argc,char**argv) try {
    if(argc==3&&string(argv[1])=="switch"){
        string m=argv[2];
        if(m=="kde"||m=="omarchy"||m=="gaming-mode"||m=="back")return desktop_switch(m);
    }
    string rt=env("XDG_RUNTIME_DIR"),bridge=rt+"/command-omarchy";
    check(getuid()!=0&&rt=="/run/user/"+to_string(getuid())&&owned(bridge,S_IFDIR),"seat owner");
    string way=env("WAYLAND_DISPLAY");
    check(way.starts_with("wayland-")&&digits(way.substr(8))&&owned(rt+"/"+way,S_IFSOCK),"Wayland socket");
    if(argc==3&&string(argv[1])=="launch"&&string(argv[2])=="modes"){
        check(getuid()==1000&&geteuid()==1000&&env("HOME")=="/home/deck","desktop account");
        // The manager launches outside the capsule, on the same user's Wayland display.
        vector<string> args={"/usr/bin/systemd-run","--user","--quiet","--collect","--service-type=exec",
                    "--unit=command-modes-omarchy","--setenv=XDG_SESSION_TYPE=wayland",
                    "--setenv=XDG_CURRENT_DESKTOP=Hyprland","--setenv=SDL_VIDEODRIVER=wayland",
                    "--setenv=WAYLAND_DISPLAY="+way};
        // Steam needs this compositor's Xwayland and Hyprland endpoints when
        // the launcher calls back into the capsule. Wayland-only seats can still switch.
        string disp=env("DISPLAY"),signature=env("HYPRLAND_INSTANCE_SIGNATURE");
        if(disp.ends_with(".0"))disp.resize(disp.size()-2);
        if(disp.starts_with(':')&&digits(disp.substr(1))&&owned("/tmp/.X11-unix/X"+disp.substr(1),S_IFSOCK)
           &&!signature.empty()&&signature.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==string::npos
           &&owned(rt+"/hypr/"+signature+"/.socket.sock",S_IFSOCK)){
            args.push_back("--setenv=DISPLAY="+disp);
            args.push_back("--setenv=HYPRLAND_INSTANCE_SIGNATURE="+signature);
            // The original seat binds /usr/local/bin/command-os-session
            // into the capsule and defaults to /usr/lib/command-os/omarchy.
            if(!access("/run/command-os/bin/command-os-session",X_OK) &&
               !access("/run/command-os/omarchy/omarchy-session.lua",R_OK)){
                args.push_back("--setenv=COMMAND_OS_SESSION_BIN=/run/command-os/bin/command-os-session");
                args.push_back("--setenv=COMMAND_OMARCHY_LIB=/run/command-os/omarchy");
            }
        }
        auto provider=desktop_graphics(false);
        if(!provider.empty()){
            args.insert(args.end(),provider.begin(),provider.end());
            args.push_back("--setenv=COMMAND_INTEL_DESKTOP_ICD="+env("VK_DRIVER_FILES"));
        }
        args.push_back("--");
        const char *wrapper="/run/command-os/bin/command-os-graphics";
        if(provider.empty()&&!access(wrapper,X_OK))args.insert(args.end(),{wrapper,"--"});
        args.push_back("/home/deck/.local/share/command-modes/current/command-modes");
        return run(args);
    }
    string disp=env("DISPLAY");
    if(disp.ends_with(".0"))disp.resize(disp.size()-2);
    check(disp.starts_with(':')&&digits(disp.substr(1))&&owned("/tmp/.X11-unix/X"+disp.substr(1),S_IFSOCK),"X11 socket");
    umask(0077);
    if(argc==2&&string(argv[1])=="ready") {
        if(!getenv("COMMAND_VM_TEST"))return 0;
        int fd=open((bridge+"/cube.tmp").c_str(),O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
        check(fd>=0,"report open");
        unsetenv("LIBGL_ALWAYS_SOFTWARE");
        int code=run({graphics+"/cube","reference"},fd);
        dprintf(fd,"COMMAND CUBE %s result=%d\n",code?"FAIL":"PASS",code);
        close(fd);fs::rename(bridge+"/cube.tmp",bridge+"/cube.log");
        return code;
    }
    check(argc==3&&string(argv[1])=="switch","use launch modes or switch steam, gaming, gaming-800p, desktop, kde, omarchy, gaming-mode or back");
    const string mode=argv[2],prev=bridge+"/previous";
    const bool nested=mode=="gaming-800p";
    check(mode=="desktop"||mode=="steam"||mode=="gaming"||nested,"unsupported mode");
    if(mode=="desktop"){
        string id;ifstream(prev)>>id;
        return digits(id)?focus(id):0;
    }
    if(nested){
        check(getuid()==1000&&geteuid()==1000&&env("HOME")=="/home/deck","desktop account");
        check(!steam_running(),"Exit Steam before starting Big Picture at 800p.");
        check(!access("/run/command-os/lib/command-desktop-ready",X_OK),
              "Gamescope startup monitor unavailable");
        check(!access("/run/command-os/bin/command-fan-max",X_OK)&&
              !access("/run/command-cooling.request",R_OK)&&
              run({"/usr/bin/systemctl","is-active","--quiet","command-cooling.service"})==0,
              "cooling service unavailable");
    }
    // The host user manager owns the real Steam home. Check again inside
    // the launch namespace, where /tmp may be a separate small tmpfs.
    const string guard="/run/command-os/bin/command-steam-check";
    bool cold=!steam_running();
    bool guarded=cold && !access(guard.c_str(),X_OK);
    if(guarded)check(run({guard,"client"})==0,"Check the Steam profile and storage before switching workspaces.");
    auto provider=desktop_graphics(true);
    string current=workspace();
    if(digits(current)){
        int f=open(prev.c_str(),O_WRONLY|O_TRUNC|O_CREAT|O_NOFOLLOW,0600);
        check(f>=0,"previous workspace");
        dprintf(f,"%s\n",current.c_str());close(f);
    }
    string target="steam://open/main";
    if(mode=="gaming")target=cold?"-gamepadui":"steam://open/bigpicture";
    check(focus("name:steam")==0,"Steam workspace");
    vector<string> args={"/usr/bin/systemd-run","--user","--collect","--quiet",
        "--setenv=DISPLAY="+disp,"--setenv=WAYLAND_DISPLAY="+way,
        "--setenv=XDG_SESSION_TYPE=wayland"};
    if(provider.empty()){
        provider={"--setenv=LD_LIBRARY_PATH="+graphics+"/lib:"+graphics+"/lib32",
            "--setenv=LIBGL_DRIVERS_PATH="+graphics+"/lib/dri:"+graphics+"/lib32/dri:/usr/lib32/dri",
            "--setenv=VK_DRIVER_FILES="+graphics+"/share/vulkan/icd.d/intel_hasvk_icd.json",
            "--setenv=GBM_BACKENDS_PATH="+graphics+"/lib/gbm:"+graphics+"/lib32/gbm",
            "--setenv=__EGL_VENDOR_LIBRARY_FILENAMES="+graphics+"/share/glvnd/egl_vendor.d/50_mesa.json",
            "--setenv=__GLX_VENDOR_LIBRARY_NAME=mesa",
            "--setenv=VK_ICD_FILENAMES="+graphics+"/share/vulkan/icd.d/intel_hasvk_icd.json"};
    }
    args.insert(args.end(),provider.begin(),provider.end());
    if(nested){
        // The service runs on the host. Give Gamescope a private Xwayland and
        // runtime directory while keeping audio on the real desktop graph.
        args.insert(args.end(),{"--unit=command-steam-800p","--service-type=exec",
            "--setenv=COMMAND_FAN_METHOD=applesmc",
            "--","/run/command-os/bin/command-fan-max","--","/usr/bin/bwrap","--die-with-parent",
            "--dev-bind","/","/","--tmpfs","/tmp","--perms","0700","--dir","/tmp/session",
            "--perms","1777","--dir","/tmp/.X11-unix","--chdir","/home/deck",
            "--unsetenv","DISPLAY","--unsetenv","XAUTHORITY","--unsetenv","DBUS_SESSION_BUS_ADDRESS",
            "--setenv","WAYLAND_DISPLAY",rt+"/"+way,"--setenv","XDG_RUNTIME_DIR","/tmp/session",
            "--setenv","XDG_CURRENT_DESKTOP","Hyprland","--setenv","PIPEWIRE_RUNTIME_DIR",rt,
            "--setenv","PULSE_SERVER","unix:"+rt+"/pulse/native","--","/usr/bin/dbus-run-session",
            "--","/run/command-os/lib/command-desktop-ready","supervise",
            "/usr/bin/gamescope","--backend","wayland","-f","-w","1280","-h","800",
            "-W","1280","-H","800","-r","30","--","/usr/bin/steam","-gamepadui"});
    }else{
        if(owned(bridge+"/Xauthority",S_IFREG))args.push_back("--setenv=XAUTHORITY="+bridge+"/Xauthority");
        args.insert(args.end(),{"--","/usr/bin/bwrap","--dev-bind","/","/","--tmpfs","/tmp",
            "--ro-bind",bridge+"/X11-unix","/tmp/.X11-unix","--","/usr/bin/steam",target});
    }
    if(guarded)args.insert(args.end()-2,{guard,"launch"});
    int code=run(args);
    if(code&&digits(current))focus(current);
    return code;
} catch(exception const&e){cerr<<"Command session: "<<e.what()<<'\n';return 1;}

