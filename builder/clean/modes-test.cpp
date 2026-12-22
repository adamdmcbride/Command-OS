// Native Linux only. Use a disposable builder and the pinned vendor root.
// The mount namespace and new overlay isolate all writes from the source.
#define main builder_main
#include "main.cpp"
#undef main

static void round_trip(bool pi,Path root,Path out) {
    auto home=root/(pi?"home/steamos":"home/deck");
    auto store=home/".local/share/command-modes";
    auto marker=home/"preserve.txt";
    require(!fs::exists(fs::symlink_status(marker)),"existing marker");
    write_text(marker,"unchanged\n");
    run({"chown","1000:1000",marker});
    install_modes(pi,root,out);
    auto key=fs::read_symlink(store/"current");
    auto pin=read_text(out/"command-modes.sha256").substr(0,64);
    require(!fs::exists(root/"usr/local/bin/.command-modes-factory"),"stale staging file");
    require(!mount(root.c_str(),root.c_str(),nullptr,MS_BIND,nullptr),"bind test root");
    require(!mount(nullptr,root.c_str(),nullptr,MS_BIND|MS_REMOUNT|MS_RDONLY,nullptr),"read-only test root");
    check_modes(pi,root,out);
    require(!umount(root.c_str()),"unmount read-only root");
    bool refused=false;
    try {install_modes(pi,root,out);}
    catch(const runtime_error& e){refused=string(e.what()).starts_with("existing launcher store");}
    require(refused,"existing store accepted");

    // Distinct valid ELF payload, never executed. Damage it after activation.
    auto trial=root/"usr/local/bin/.command-modes-test";
    require(!fs::exists(fs::symlink_status(trial)),"existing trial file");
    install(out/"modes/command-modes",trial,"0644");
    ofstream(trial,ios::app)<<"trial";
    run({"sha256sum"},out/"trial.hash",trial);
    auto other=read_text(out/"trial.hash").substr(0,64);
    require(other!=pin,"unchanged trial");
    modes_update(pi,root,{"stage","test-two","/usr/local/bin/.command-modes-test",other});
    modes_update(pi,root,{"activate","test-two",other});
    auto file=store/"releases/test-two/command-modes";
    require(fs::equivalent(store/"current/command-modes",file),"wrong trial selection");
    modes_update(pi,root,{"status","test-two",other});
    ofstream(file,ios::app)<<"broken";
    refused=false;
    try {modes_update(pi,root,{"status","test-two",other});}
    catch(const runtime_error&){refused=true;}
    require(refused,"damaged release accepted");
    modes_update(pi,root,{"rollback","factory",pin});
    check_modes(pi,root,out);
    require(read_text(marker)=="unchanged\n" && fs::read_symlink(store/"current")==key,
            "user file or factory selection changed");
    cout<<"PASS factory, read-only check, update, damage detection and rollback"<<endl;
}

int main(int argc,char **argv) try {
    require(argc==4 && !geteuid(),"usage as root: modes-test ROOT.IMG CMAKE-BUILD NEW-OUTPUT");
    struct utsname host{};
    require(!uname(&host),"uname");
    bool pi=string(host.machine)=="aarch64";
    auto target=release(pi);
    require(host.machine==target.arch,"unsupported builder");
    Path image=fs::absolute(argv[1]),bin=fs::absolute(argv[2]),out=fs::absolute(argv[3]);
    verify(image,target.root);
    require(unshare(CLONE_NEWNS|CLONE_NEWNET)==0 &&
            !mount(nullptr,"/",nullptr,MS_REC|MS_PRIVATE,nullptr),"private namespaces required");
    prepare_workspace(out);
    auto root=out/"root";
    mount_ro(image,out/"vendor",",rescue=nologreplay,subvolid=5");
    for(auto dir:{"upper","work","root"})fs::create_directory(out/dir);
    fs::current_path(out);
    require(!mount("overlay","root","overlay",0,"lowerdir=vendor,upperdir=upper,workdir=work"),
            "test overlay mount");
    auto home=root/(pi?"home/steamos":"home/deck");
    fs::create_directories(home/".local/share/applications");
    fs::permissions(home,fs::perms::owner_all);
    run({"chown","-Rh","1000:1000",home});
    install(bin/"command-modes",out/"modes/command-modes","0755");
    install(bin/"command-update",root/"usr/local/bin/command-update","0755");
    round_trip(pi,root,out);
    return 0;
} catch(const exception& e){cerr<<"modes-test: "<<e.what()<<'\n';return 1;}
