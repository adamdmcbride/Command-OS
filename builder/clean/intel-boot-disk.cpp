// Unprivileged Linux fixture builder. Reuse both production disk functions.
#define main builder_main
#include "main.cpp"
#undef main

int main(int argc,char **argv) try {
    require(argc==3 && getuid()!=0,"usage: intel-boot-disk INPUT NEW-OUTPUT as a regular user");
    Path in=fs::absolute(argv[1]), out=fs::absolute(argv[2]);
    auto disk=out/"test.img", root=out/"fixture";
    prepare_workspace(out);
    partition(false,out,disk);
    install(in/"linux",root/"boot/vmlinuz-linux-neptune-72");
    install(in/"bootx64.efi",root/"usr/lib/systemd/boot/efi/systemd-bootx64.efi");
    install(in/"command-initramfs.img",root/"boot/command-initramfs.img");
    firmware(false,out,root,disk);
    // Staged only by the test operator after a successful normal boot.
    auto trial=read_text(out/"esp/loader/entries/command.conf");
    require(trial.ends_with('\n'),"incomplete loader entry");
    trial.pop_back();
    auto id=read_text(out/"uuid").substr(0,36);
    auto next=read_text("/proc/sys/kernel/random/uuid").substr(0,36);
    auto pos=trial.find(id);
    require(next.size()==36 && id!=next && pos!=string::npos,"invalid trial root UUID");
    trial.replace(pos,id.size(),next);
    write_text(out/"trial-uuid",next+"\n");
    write_text(out/"command-trial+1.conf","sort-key command\nversion 2\n"+trial+" command.test=reject\n");
    write_text(out/"loader.conf","timeout 1\neditor no\n");
    auto tree=out/"marker";
    for(auto d:{"dev","proc","sys","run","tmp","etc","usr","sbin"}) fs::create_directories(tree/d);
    write_text(tree/"intel-fixture","");
    write_text(tree/"expected-uuid",id);
    install(in/"init",tree/"sbin/init","0755");
    install(root/"etc/fstab",tree/"etc/fstab");
    // Populate only this new test root without a host mount or loop device.
    // Keep the UUID referenced by the firmware entry.
    run({"mkfs.ext4","-q","-F","-m","1","-b","4096","-L","COMMAND-ROOT","-U",id,
         "-E","nodiscard,offset="+to_string(offset),"-d",tree,disk,to_string(root_size/4096)});
    run({"sfdisk","--verify",disk});
    run({"cmp","-n",to_string(256*MiB),out/"boot.fat",disk,"0",to_string(4*MiB)});
    // Keep user state on a third filesystem. The trial never mounts the
    // original root and the recovered OS never mounts the rejected root.
    write_text(tree/"expected-uuid",next);
    write_text(tree/"etc/fstab","UUID="+next+" / ext4 defaults 0 1\n");
    write_text(tree/"trial-only","candidate\n");
    for(auto name:{"trial.img","home.img"}) {
        write_text(out/name,"");
        fs::resize_file(out/name,96*MiB);
    }
    run({"mkfs.ext4","-q","-F","-U",next,"-d",tree,out/"trial.img"});
    run({"mkfs.ext4","-q","-F",out/"home.img"});
    cout<<"COMMAND_INTEL_TEST_DISK "<<id<<endl;
    return 0;
} catch(const exception& e) {cerr<<e.what()<<endl;return 1;}
