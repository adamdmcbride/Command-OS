// Test the actual pinned ARM64 payload without creating a boot disk.
#define main builder_main
#include "main.cpp"
#undef main

int main(int argc,char** argv) try {
    require(argc==4 && !geteuid(),"usage as root: gamescope-test ROOT.IMG PI5-CACHE NEW-OUTPUT");
    struct utsname host{};
    require(!uname(&host) && host.machine==release(true).arch,"native ARM64 builder required");
    Path image=fs::absolute(argv[1]),dir=fs::absolute(argv[2]),out=fs::absolute(argv[3]);
    verify(image,release(true).root);
    require(unshare(CLONE_NEWNS|CLONE_NEWNET)==0 &&
            !mount(nullptr,"/",nullptr,MS_REC|MS_PRIVATE,nullptr),"private namespaces required");
    prepare_workspace(out);
    auto root=out/"root";
    mount_ro(image,out/"vendor",",rescue=nologreplay,subvolid=5");
    for(auto name:{"root","upper","work"})fs::create_directory(out/name);
    auto cwd=fs::current_path();
    fs::current_path(out);
    require(!mount("overlay","root","overlay",0,"lowerdir=vendor,upperdir=upper,workdir=work"),
            "test overlay mount");
    fs::current_path(cwd);
    build_valve_helpers(dir,out,root);
    build_gamescope(dir,out,root);
    write_text(root/"usr/local/lib/command-os/switch.env",pi_switch_settings());
    require(!mount(root.c_str(),root.c_str(),nullptr,MS_BIND,nullptr),"bind test root");
    require(!mount(nullptr,root.c_str(),nullptr,MS_BIND|MS_REMOUNT|MS_RDONLY,nullptr),"read-only test root");
    check_gamescope(root,out);
    require(!umount(root.c_str()),"unmount read-only root");
    auto dest=root/pi_scope.substr(1);
    auto util=dest/"scripts/00-gamescope/common/util.lua";
    ofstream(util,ios::app)<<"changed";
    bool rejected=false;
    try {check_scope_files(dest,out);}
    catch(const runtime_error& e){rejected=string(e.what())=="checksum mismatch "+util.string();}
    require(rejected,"modified Lua script accepted");
    cout<<"PASS ARM64 Gamescope, Steam helper round trip, read-only checks and damaged script rejection\n";
    return 0;
} catch(const exception& e){cerr<<"gamescope-test: "<<e.what()<<'\n';return 1;}
