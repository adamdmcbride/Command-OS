// Build from the checkout root in a dedicated native Linux builder.
#include "inputs.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <grp.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#endif
namespace fs=std::filesystem;
using namespace std;
using Path=fs::path;
static void require(bool ok,string message) { if(!ok) throw runtime_error(message); }
static bool board_build() {
    const char* package=getenv("COMMAND_KERNEL_PACKAGE");
    if(!package)return false;
    require(Path(package).is_absolute(),"COMMAND_KERNEL_PACKAGE must be an absolute directory");
    return true;
}
static void run(vector<string> args,Path output={},Path input={}) {
    vector<char*> argv;
    for(auto &a:args) argv.push_back(a.data());
    argv.push_back(nullptr);
    pid_t pid=fork();
    require(pid>=0,"fork");
    if(!pid) {
        if(!output.empty() && dup2(open(output.c_str(),O_CREAT|O_EXCL|O_WRONLY,0644),1)<0) _exit(126);
        if(!input.empty() && dup2(open(input.c_str(),O_RDONLY),0)<0) _exit(126);
        execvp(argv[0],argv.data());
        perror(argv[0]); _exit(127);
    }
    int status;
    while(waitpid(pid,&status,0)<0) if(errno!=EINTR) throw runtime_error("waitpid");
    require(WIFEXITED(status)&&WEXITSTATUS(status)==0,"failed: "+args.front()+" "+(args.size()>1?args[1]:""));
}
#ifdef __linux__
static string read_text(Path path) {
    ifstream f(path);
    require(bool(f),"cannot read "+path.string());
    return string(istreambuf_iterator<char>(f),{});
}
static void write_text(Path path,const string& text) {
    fs::create_directories(path.parent_path());
    require(!fs::is_symlink(path),"unexpected link "+path.string());
    ofstream out(path);
    out.exceptions(ios::badbit|ios::failbit);
    out<<text;out.close();
}
#endif
static void verify(Path path,string digest,const vector<string>& alternatives={}) {
    require(fs::is_regular_file(fs::symlink_status(path)),"missing regular file "+path.string());
    auto valid=[](const string& s){return s.size()==64 && s.find_first_not_of("0123456789abcdef")==string::npos;};
    require(valid(digest) && all_of(alternatives.begin(),alternatives.end(),valid),"invalid pin");
    // Use stdin so arbitrary filenames never enter the checksum file format.
    int p[2];require(pipe(p)==0,"pipe");
    auto child=fork();require(child>=0,"fork");
    if(!child) {
        close(p[0]);
        if(dup2(p[1],1)<0||dup2(open(path.c_str(),O_RDONLY|O_NOFOLLOW),0)<0) _exit(126);
        execlp("sha256sum","sha256sum",nullptr);_exit(127);
    }
    close(p[1]);char hash[128]{};
    auto n=read(p[0],hash,sizeof(hash));close(p[0]);
    int status;
    string actual(hash,64);
    require(waitpid(child,&status,0)==child&&status==0&&n>=64&&
            (actual==digest || find(alternatives.begin(),alternatives.end(),actual)!=alternatives.end()),
            "checksum mismatch "+path.string());
    cout<<"verified "<<string(hash,64)<<"  "<<path.filename()<<endl;
}
template<class Fetch>
static void populate(Path dest,string pin,bool fetch,const vector<string>& alternatives,Fetch produce) {
    if(fetch && !fs::exists(fs::symlink_status(dest))) {
        Path part=dest.string()+".partial";
        require(!fs::exists(fs::symlink_status(part)),"inspect previous partial first: "+part.string());
        produce(part);
        verify(part,pin,alternatives);
        fs::rename(part,dest);
    } else verify(dest,pin,alternatives);
}
static void cached(Path dest,string pin,vector<string> command,bool fetch,bool redirect=false,const vector<string>& alternatives={}) {
    populate(dest,pin,fetch,alternatives,[&](Path part) {
        if(!redirect) command.push_back(part);
        run(command,redirect?part:Path{});
    });
}
template<class Download>
static void asset_file(const Asset& a,Path dir,bool fetch,Download download) {
    populate(dir/a.name,a.sha,fetch,a.alternatives,[&](Path part) {
        // Only a transfer failure can select a mirror. A completed download
        // with the wrong digest remains a hard stop, as does an old partial.
        for(size_t i=0;;++i) {
            const auto& url=i?a.mirrors.at(i-1):a.url;
            try { download(url,part); return; }
            catch(const runtime_error&) {
                if(i==a.mirrors.size()) throw;
                if(fs::is_regular_file(fs::symlink_status(part))) fs::remove(part);
                require(!fs::exists(fs::symlink_status(part)),"unexpected partial "+part.string());
                cerr<<"transfer failed for "<<url<<", trying "<<a.mirrors[i]<<'\n';
            }
        }
    });
}
static void inputs(const Release& r,Path dir,bool fetch) {
    for(auto &a:r.files)
        asset_file(a,dir,fetch,[&](const string& url,Path part) {
            run({"curl","-q","--proto","=https","--fail","--location","--connect-timeout","20",
                 "--retry",a.mirrors.empty()?"3":"1",url,"-o",part});
        });
    auto index=dir/"rootfs.img.caibx";
    cached(index,r.index,{"unsquashfs","-cat",dir/"base.raucb","rootfs.img.caibx"},fetch,true);
    cached(dir/"root.img",r.root,{"desync","extract","-k","-n","8","--error-retry","7","--store",r.store,index},fetch);
}
#ifdef __linux__
#ifdef COMMAND_OFFLINE_STEAM
#include "steam.hpp"
#endif
#include "image.hpp"
#include "kernel.hpp"
#include "disk.hpp"
#endif
int main(int argc,char** argv) try {
    require(argc>=3,"usage: command-build plan|fetch|verify|build|build-compact pi5|intel [CACHE [NEW-OUTPUT]]");
    string op=argv[1],target=argv[2];
    require(target=="pi5"||target=="intel","unknown target");
    auto r=release(target=="pi5");
    if(board_build()) {
        const bool pi=target=="pi5";
        string id=pi?"2054aebe68aaef8082a7126543acfffe1a2b1234":"7fb148e3c7381f7d093cc7bff94ffdbe547a2fd7";
        auto mesa=find_if(r.files.begin(),r.files.end(),[](const Asset& a){return a.name=="mesa.tar.xz";});
        require(mesa!=r.files.end(),"missing Mesa input");
        *mesa={"mesa-27.tar.gz",pi?"b9be968e1a650f4371c763a330a1283900e8c9eaf9bf5278536dd4350937b969":
             "09e76d047554aae63bf54f059bc3959f4e6a9aefd5223cdb12ba2a631a78595f",
             "https://gitlab.freedesktop.org/mesa/mesa/-/archive/"+id+"/mesa-"+id+".tar.gz"};
    }
#ifdef __linux__
    if(target=="pi5" && (op=="fetch" || op=="build" || op=="build-compact")) {
        for(auto path:{"builder/configure-root.py","builder/verify-boot.sh","components/pi5/split_donor.py",
                       "components/pi5/prepare_layer.py","components/pi5/install_root.py",
                       "components/omarchy/prepare-v3dv.sh","components/omarchy/install-integration.sh",
                       "components/gaming/install-overlay.py"})
            require(fs::is_regular_file(fs::symlink_status(path)) && fs::file_size(path)>0,
                    "missing Pi image input "+string(path)+" (run from repository root)");
    }
#endif
#if defined(__linux__) && defined(COMMAND_OFFLINE_STEAM)
    if(target=="intel")
        for(const auto& pkg:steam_cache::packages())r.files.push_back(pkg.asset);
#endif
    if(op=="plan" && argc==3) {
        cout<<target<<" "<<r.arch<<'\n';
        for(auto &a:r.files) cout<<a.name<<" "<<a.sha<<" "<<a.url<<'\n';
        cout<<"rootfs.img.caibx "<<r.index<<"\nroot.img "<<r.root<<" "<<r.store
            <<"\nomarchy-root.sfs "<<r.capsule<<" arch/"<<r.arch<<"/omarchy-root.sfs\n";
#ifdef __linux__
        if(!board_build())cout<<mesa_bundle_name(target=="pi5")<<" "<<mesa_bundle_digest(target=="pi5")<<" private override\n";
#endif
        return 0;
    }
    const bool build=op=="build" || op=="build-compact";
    require(((op=="fetch"||op=="verify")&&argc==4)||(build&&argc==5),"wrong operation or arguments");
    Path dir=fs::absolute(argv[3])/target;
    if(op=="fetch") fs::create_directories(dir);
    require(fs::is_directory(dir)&&!fs::is_symlink(dir),"missing cache "+dir.string());
#ifdef __linux__
    if(board_build())require(!fs::exists(fs::symlink_status(dir/mesa_bundle_name(target=="pi5"))),
                             "board build refuses prebuilt graphics");
#endif
    if(build) {
#ifdef __linux__
        struct utsname host{};
        require(!uname(&host)&&r.arch==host.machine,"native Linux architecture required");
        require(!geteuid()&&fs::is_regular_file("builder/clean/main.cpp"),"run as root in a disposable Linux builder at checkout root");
        require(!fs::exists(fs::symlink_status(argv[4])),"choose a new output directory");
        if((board_build()||!pinned_mesa(target=="pi5",dir)) && target=="intel")intel_pkgconfig("/");
#else
        throw runtime_error("Linux required");
#endif
    }
#ifdef __linux__
    if(!build && !board_build())pinned_mesa(target=="pi5",dir);
#endif
    inputs(r,dir,op=="fetch");
#ifdef __linux__
    if(build) image(r,dir,fs::absolute(argv[4]),op=="build-compact");
#endif
    return 0;
} catch(const exception& e) {
    cerr<<"command-build: "<<e.what()<<'\n';return 1;
}
