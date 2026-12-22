// Offline port of the existing Command OS desktop integration to the Intel image.
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <stdexcept>
#include <unistd.h>
namespace fs=std::filesystem;
using namespace std;
string read(const fs::path& p) {
    ifstream in(p);if(!in)throw runtime_error(p.string());
    return string(istreambuf_iterator<char>(in), {});
}
void write(const fs::path& p,const string& s,bool exec=false){
    fs::create_directories(p.parent_path());
    auto t=p;t+=".intel-part";
    if(fs::exists(t)||fs::is_symlink(t))throw runtime_error(t.string());
    ofstream out(t);out.exceptions(ios::badbit|ios::failbit);
    out<<s;out.close();
    fs::permissions(t,fs::perms(exec?0755:0644));fs::rename(t,p);
}
void patch(string& s,string before,string after){
    auto at=s.find(before);
    if(at==string::npos||s.find(before,at+before.size())!=string::npos)throw runtime_error("bad anchor "+before);
    s.replace(at,before.size(),after);
}
string intel_session(const fs::path& base) {
    auto session=read(base/"command-omarchy-session");
    patch(session,"== aarch64","== x86_64");
    patch(session,"Omarchy ARM desktop","Omarchy Intel desktop");
    patch(session,"ld-linux-aarch64.so.1","ld-linux-x86-64.so.2");
    if(session.find("aarch64")!=string::npos)throw runtime_error("unconverted ARM launcher");
    return session;
}
int main(int argc,char** argv) try {
    if(argc!=3)return 2;
    auto base=fs::canonical(argv[2]);
    // The private test package needs the same conversion as the image builder.
    if(string(argv[1])=="--emit-session"){
        cout<<intel_session(base);
        return cout.flush()?0:1;
    }
    fs::path root=fs::canonical(argv[1]);
    if(root!="/var/tmp/command-intel11/root"||geteuid()!=0||
       read(root/"etc/os-release").find("20261208.2")==string::npos)return 3;
    auto lib=root/"usr/lib/command-os/omarchy";
    write(root/"usr/bin/command-omarchy-session",intel_session(base),true);
    for(auto file:{"uwsm-app","systemd-run","command-omarchy-ready","omarchy-session.lua"})
        write(lib/file,read(base/file),string(file)!="omarchy-session.lua");
    for(auto file:{"command-modes.desktop","command-os-steam.desktop","command-os-return-to-gaming.desktop"})
        write(lib/"share/applications"/file,read(base/"share/applications"/file));
    auto entry=read(base/"command-omarchy.desktop");
    patch(entry,"/usr/local/bin/command-os-session run desktop","/usr/bin/command-omarchy-session");
    write(root/"usr/share/wayland-sessions/command-omarchy.desktop",entry);
    for(auto file:{"opt-commandos-omarchy-media.mount","opt-commandos-omarchy-root.mount","opt-commandos-omarchy-root.automount"})
        write(root/"etc/systemd/system"/file,read(base/file));
    for(auto p:{"opt/commandos/omarchy/media","opt/commandos/omarchy/root","var/lib/command-os/omarchy"})
        fs::create_directories(root/p);
    cout<<"Intel Omarchy integration installed\n";
} catch(exception const&e){cerr<<e.what()<<"\n";return 1;}
