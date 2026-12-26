// Unprivileged host test. The original disk is never passed to a VM.
// Only newly created scratch files are opened by the filesystem writers.
#define main builder_main
#include "main.cpp"
#undef main

static void edit(const string& command) {
    run({"debugfs","-w","-R",command,"trial.img"});
}

static void extract(const string& name,const string& local) {
    run({"debugfs","-R","dump /"+name+" "+local,"home.img"});
    require(fs::is_regular_file(local),"missing VM result "+local);
}

static string uuid(const Path& file) {
    auto value=read_text(file).substr(0,36);
    require(value.size()==36 && value.find_first_not_of("0123456789abcdef-")==string::npos,"UUID");
    return value;
}

static void boot(const string& phase,const string& expected,const Path& firmware_code) {
    const auto log=phase+".log";
    try {
        run({"timeout","-k","5","210","qemu-system-x86_64","-nodefaults","-no-user-config",
             "-M","q35","-accel","tcg","-cpu","max","-smp","2","-m","2200","-nic","none",
             "-display","none","-monitor","none","-serial","stdio","-no-reboot","-device","VGA",
             "-device","virtio-rng-pci","-drive","if=pflash,unit=0,format=raw,readonly=on,file="+firmware_code.string(),
             "-drive","if=pflash,unit=1,format=raw,file=nvram.fd",
             "-drive","if=none,id=disk,format=raw,file=test.img","-device","nvme,drive=disk,serial=COMMANDTESTBOOT",
             "-drive","if=none,id=trial,format=raw,file=trial.img","-device","virtio-blk-pci,drive=trial,serial=COMMANDTESTNEXT",
             "-drive","if=none,id=home,format=raw,file=home.img","-device","virtio-blk-pci,drive=home,serial=COMMANDTESTHOME"},
             log,"/dev/null");
        extract(phase,phase+".args");
        auto args=read_text(phase+".args");
        require(args.find("root=UUID="+expected+" ")!=string::npos,"wrong root");
        require((args.find("command.test=reject")!=string::npos)==(phase=="rejected"),"wrong entry");
        cout<<phase<<" UUID "<<expected<<endl;
    } catch(...) {
        if(fs::is_regular_file(log)) {
            auto text=read_text(log);
            cerr<<text.substr(text.size()>4096?text.size()-4096:0)<<endl;
        }
        throw;
    }
    for(string name:{"save.bin","recent.bin"}) {
        if(name=="recent.bin" && phase=="baseline")continue;
        auto file=phase+"-"+name;
        extract("deck/Games/"+name,file);
        require(fs::file_size(file)==4096,"bad save size");
        auto first=(name=="save.bin"?"baseline-":"rejected-")+name;
        require(read_text(first)==read_text(file),"changed save "+name);
        run({"sha256sum",file});
    }
}

int main(int argc,char** argv) try {
    require(argc==5 && getuid()!=0 && geteuid()!=0,
            "usage: intel-recovery IMAGE TEST-INIT OVMF-DIRECTORY NEW-OUTPUT as a regular user");
    const auto image=fs::absolute(argv[1]), checker=fs::absolute(argv[2]), ovmf=fs::absolute(argv[3]);
    const auto out=fs::absolute(argv[4]);
    require(fs::is_regular_file(fs::symlink_status(image)) && fs::file_size(image)==offset+root_size+MiB,
            "expected a complete Intel disk file");
    prepare_workspace(out);
    fs::current_path(out);
    require(fs::space(".").available>=44ULL*1024*MiB,"need 44 GiB of scratch space");
    run({"sha256sum",image},"original.sha");
    run({"cp","--sparse=always",image,"test.img"});
    fs::permissions("test.img",fs::perms(0600));
    run({"dd","if=test.img","of=trial.img","bs=1M","skip="+to_string(offset/MiB),
         "count="+to_string(root_size/MiB),"conv=sparse","status=none"});
    require(fs::file_size("trial.img")==root_size,"short root copy");
    run({"blkid","-p","-s","UUID","-o","value","trial.img"},"uuid");
    const auto original=uuid("uuid"), next=uuid("/proc/sys/kernel/random/uuid");
    require(original!=next,"duplicate UUID");
    fs::copy_file(checker,"init");
    fs::permissions("init",fs::perms(0755));
    write_text(out/"expected",original);
    edit("write init /intel-check");
    edit("set_inode_field /intel-check mode 0100755");
    edit("write expected /expected-uuid");
    edit("write expected /intel-fixture");
    // Copy the instrumented root back once. Only the trial copy gets a new UUID.
    run({"dd","if=trial.img","of=test.img","bs=1M","seek="+to_string(offset/MiB),
         "conv=notrunc","status=none"});
    run({"tune2fs","-U",next,"trial.img"});
    write_text(out/"expected",next);
    edit("rm /expected-uuid");
    edit("write expected /expected-uuid");
    edit("write expected /trial-only");
    write_text(out/"fstab","UUID="+next+" / ext4 defaults 0 1\n");
    edit("rm /etc/fstab");
    edit("write fstab /etc/fstab");
    write_text(out/"home.img","");
    fs::resize_file("home.img",96*MiB);
    run({"mkfs.ext4","-q","-F","home.img"});
    fs::copy_file(ovmf/"OVMF_VARS_4M.fd","nvram.fd");
    fs::permissions("nvram.fd",fs::perms(0600));
    const auto code=ovmf/"OVMF_CODE_4M.fd";
    const string esp="test.img@@4194304", entry="::/loader/entries/command.conf";
    run({"mcopy","-i",esp,entry,"original.conf"});
    auto command=read_text("original.conf");
    require(command.ends_with('\n') && command.find("root=UUID="+original+" ")!=string::npos,
            "unexpected boot entry");
    command.pop_back();
    command+=" init=/intel-check console=ttyS0,115200 command.test.full=1 panic=3";
    write_text(out/"baseline.conf",command+"\n");
    run({"mcopy","-o","-i",esp,"baseline.conf",entry});
    boot("baseline",original,code);
    command.replace(command.find(original),original.size(),next);
    write_text(out/"trial.conf","sort-key command\nversion 2\n"+command+" command.test=reject\n");
    write_text(out/"loader.conf","timeout 1\neditor no\n");
    run({"mcopy","-o","-i",esp,"loader.conf","::/loader/loader.conf"});
    run({"mcopy","-i",esp,"trial.conf","::/loader/entries/command-trial+1.conf"});
    boot("rejected",next,code);
    run({"mdir","-b","-i",esp,"::/loader/entries/"},"entries");
    require(read_text("entries").find("command-trial+0-1.conf")!=string::npos,"trial was not consumed");
    boot("restored",original,code);
    require(read_text("baseline.args")==read_text("restored.args"),"changed fallback boot arguments");
    run({"sha256sum","-c","original.sha"});
    cout<<"INTEL_FULL_ROOT_FALLBACK_OK"<<endl;
    return 0;
} catch(const exception& e) {
    cerr<<"intel-recovery: "<<e.what()<<endl;
    return 1;
}
