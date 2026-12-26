// Both layouts have a 256 MiB boot partition at 4 MiB followed by 20 GiB
// of ext4. Leave space at the end of the Intel image for the backup GPT.
static constexpr long long MiB=1048576, offset=260*MiB, root_size=20480*MiB;
static void partition(bool pi,Path out,Path disk) {
    string table=pi?"label: dos\nlabel-id: 0x434d4435\nstart=8192,size=524288,type=c\nstart=532480,size=41943040,type=83\n":
        "label: gpt\nstart=8192,size=524288,type=U\nstart=532480,size=41943040,type=L\n";
    write_text(out/"layout",table);
    write_text(disk,"");
    fs::resize_file(disk,offset+root_size+(pi?0:MiB));
    run({"sfdisk","--no-reread","--no-tell-kernel",disk},{},out/"layout");
    run({"sfdisk","--verify",disk});
    run({"mkfs.ext4","-q","-F","-m","1","-b","4096","-L","COMMAND-ROOT","-E",
        "nodiscard,offset="+to_string(offset),disk,to_string(root_size/4096)});
}
#include "board.hpp"
#include "review.hpp"
static void initramfs(Path root,Path out) {
    // Valve's holo run_hook overrides root= unconditionally. An explicit
    // configuration also prevents mkinitcpio from loading 20-steamdeck.conf.
    write_text(root/"etc/command-mkinitcpio.conf",
        "MODULES=(nvme)\nBINARIES=()\nFILES=()\n"
        "HOOKS=(base udev modconf keyboard block filesystems)\nCOMPRESSION=zstd\n");
    auto dev=root/"dev",proc=root/"proc";
    run({"mount","-t","proc","-o","ro,nosuid,nodev,noexec","proc",proc});
    run({"mount","-t","tmpfs","-o","nosuid,noexec","tmpfs",dev});
    for(string name:{"null","zero","random","urandom"}) {
        write_text(dev/name,"");
        run({"mount","--bind","/dev/"+name,dev/name});
    }
    link_to("/proc/self/fd",dev/"fd");
    for(auto [name,fd]:vector<pair<string,string>>{{"stdin","0"},{"stdout","1"},{"stderr","2"}})
        link_to("/proc/self/fd/"+fd,dev/name);
    const string init="/boot/command-initramfs.img";
    run({"chroot",root,"/usr/bin/env","-i","PATH=/usr/bin","LC_ALL=C","/usr/bin/mkinitcpio",
         "-c","/etc/command-mkinitcpio.conf","-k",board_build()?board_release(false):"/boot/vmlinuz-linux-neptune-72","-g",init});
    run({"chroot",root,"/usr/bin/env","-i","PATH=/usr/bin","LC_ALL=C","/usr/bin/lsinitcpio",init},out/"initramfs.list");
    auto files=read_text(out/"initramfs.list");
    require(files.find("hooks/holo")==string::npos && (board_build()||files.find("nvme.ko")!=string::npos) &&
            files.find("hooks/udev")!=string::npos,"unexpected initramfs contents");
    run({"umount","-R",dev});
    run({"umount",proc});
}
static void firmware(bool pi,Path out,Path root,Path disk) {
    auto fat=out/"boot.fat";
    if(pi && board_build())board_fat(out,fat);
    else if(pi) {
        fs::copy_file(out/"layer/boot.fat",fat);
        string args=read_text(out/"layer/fat-files/cmdline.txt");
        require(args.ends_with('\n'),"bad Pi kernel command line");
        args.pop_back();
        write_text(out/"cmdline.txt",args+" command.omarchy=1 command.kde=1\n");
        run({"mcopy","-o","-i",fat,out/"cmdline.txt","::/cmdline.txt"});
    } else {
        run({"blkid","-p","-O",to_string(offset),"-S",to_string(root_size),"-s","UUID","-o","value",disk},out/"uuid");
        auto uuid=read_text(out/"uuid");
        require(uuid.size()==37&&uuid.back()=='\n',"missing ext4 UUID");uuid.pop_back();
        write_text(root/"etc/fstab","UUID="+uuid+" / ext4 defaults 0 1\n");
        auto boot=out/"esp";
        install(root/"usr/lib/systemd/boot/efi/systemd-bootx64.efi",boot/"EFI/BOOT/BOOTX64.EFI");
        install(root/(board_build()?"boot/vmlinuz-command":"boot/vmlinuz-linux-neptune-72"),boot/"EFI/Command/linux");
        install(root/"boot/command-initramfs.img",boot/"EFI/Command/initramfs.img");
        write_text(boot/"loader/loader.conf","default command.conf\ntimeout 3\neditor no\n");
        write_text(boot/"loader/entries/command.conf",
            "title Command OS Intel\nlinux /EFI/Command/linux\ninitrd /EFI/Command/initramfs.img\n"
            "options root=UUID="+uuid+" rw rootfstype=ext4 rootwait efi=noruntime systemd.gpt_auto=no command.desktop=1\n");
        write_text(fat,"");fs::resize_file(fat,256*MiB);
        run({"mformat","-F","-i",fat,"-v","CMDBOOT","::"});
        run({"mcopy","-s","-i",fat,boot/"EFI",boot/"loader","::/"});
    }
    require(fs::file_size(fat)==256*MiB,"boot partition length");
    run({"fsck.fat","-n",fat});
    run({"dd","if="+fat.string(),"of="+disk.string(),"bs=1M","seek=4","conv=notrunc","status=none"});
    run({"cmp","-n",to_string(256*MiB),fat,disk,"0",to_string(4*MiB)});
}
static void prepare_workspace(Path out) {
    // Keep the workspace private even when the invoking user has a permissive
    // umask. Inside the image, desktop users must traverse system directories.
    umask(0077);
    require(fs::create_directory(out),"new output directory required");
    fs::permissions(out,fs::perms::owner_all);
    umask(0022);
}
static void check_capacity(bool compact,uintmax_t available,const string& info) {
    if(!compact) {
        require(available>=32ULL*1024*MiB,"need 32 GiB free for output and workspace");
        return;
    }
    // The disk still has a 20 GiB logical root. Only use this path when
    // the backing filesystem can compress allocated extents as we write.
    auto opts=info.substr(0,info.find('\n'));
    require(opts.starts_with("btrfs ") && (opts.find(",compress-force=zstd:")!=string::npos ||
            (opts+",").find(",compress-force=zstd,")!=string::npos),
            "compact build requires a dedicated Btrfs mount with compress-force=zstd");
    require(available>=15ULL*1024*MiB,"compact build needs 15 GiB free");
}
static string vendor_release(const Path& root,bool pi) {
    // Frame stores its build in usr/lib. The Deck image can override
    // the base distribution identity with a regular etc/os-release.
    auto file=root/"usr/lib/os-release";
    if(!pi && fs::is_regular_file(fs::symlink_status(root/"etc/os-release")))
        file=root/"etc/os-release";
    require(fs::is_regular_file(fs::symlink_status(file)),"missing vendor os-release");
    auto data=read_text(file);
    auto field=[&](const string& key) {
        string value;
        for(size_t pos=0;pos<data.size();) {
            auto end=data.find('\n',pos);
            auto line=data.substr(pos,end-pos);
            if(line.starts_with(key+"=")) {
                require(value.empty(),"duplicate vendor "+key);
                value=line.substr(key.size()+1);
                if(value.size()>=2 && value.front()=='"' && value.back()=='"')
                    value=value.substr(1,value.size()-2);
                require(!value.empty(),"empty vendor "+key);
            }
            if(end==string::npos)break;
            pos=end+1;
        }
        return value;
    };
    auto id=field("ID"),build=field("BUILD_ID");
    require(id=="steamos" && build==(pi?"20261201.6121205":intel_build),
            "unexpected vendor identity in "+file.string()+" ID="+id+" BUILD_ID="+build);
    return data;
}
static void image(const Release& r,Path dir,Path out,bool compact) {
    bool pi=r.arch=="aarch64";
    require(unshare(CLONE_NEWNS)==0,"cannot create a private mount namespace");
    require(mount(nullptr,"/",nullptr,MS_REC|MS_PRIVATE,nullptr)==0,
            "cannot make root mount private; ensure the builder root is a mount point");
    prepare_workspace(out);
    if(compact)run({"findmnt","-n","-r","-T",out,"-o","FSTYPE,OPTIONS"},out/"filesystem");
    check_capacity(compact,fs::space(out).available,compact?read_text(out/"filesystem"):"");
    Path root=out/"root",src=out/"vendor",iso=out/"iso",disk=out/"command.img.partial";
    mount_ro(dir/"root.img",src,",rescue=nologreplay,subvolid=5");
    mount_ro(dir/"omarchy.iso",iso);
    auto capsule=iso/"arch"/r.arch/"omarchy-root.sfs";
    verify(capsule,r.capsule);
    mount_ro(capsule,out/"sfs");
    mount_ro(out/"sfs/omarchy-root.img",out/"omarchy",",rescue=nologreplay,subvol=omarchy-root");
    auto vendor=vendor_release(src,pi);
    require(read_text(src/"etc/passwd").find(pi?"steamos:x:1000:1000:":"deck:x:1000:1000:")!=string::npos,"account mismatch");
    partition(pi,out,disk);
    fs::create_directory(root);
    run({"mount","-o","loop,offset="+to_string(offset)+",sizelimit="+to_string(root_size),disk,root});
    run({"rsync",compact?"-aHAXS":"-aHAX","--numeric-ids","--filter=-x btrfs.compression",src.string()+"/",root.string()+"/"});
    auto dest=root/"var/lib/command-os/omarchy";
    auto embedded=dest/"omarchy-root.sfs";
    if(compact) {
        // The desktop installer needs the capsule. Keep its bytes on the
        // read-only ISO until the compiler workspaces have been removed.
        require(!fs::exists(fs::symlink_status(embedded)),"unexpected Omarchy capsule");
        write_text(embedded,"");
        run({"mount","-o","bind,ro",capsule,embedded});
    } else install(capsule,embedded);
    verify(embedded,r.capsule);
    write_text(dest/"omarchy-root.sfs.sha256",r.capsule+"  omarchy-root.sfs\n");
    if(compact)require(fs::space(out).available>=3ULL*1024*MiB,"insufficient compact build scratch space");
    if(pi) {
        run({"python3","-B","components/pi5/split_donor.py",dir/"donor.img.xz",out/"donor"});
        run({"python3","-B","components/pi5/prepare_layer.py",out/"donor",out/"layer","--disk-id","434d4435"});
        if(compact)fs::remove_all(out/"donor");
        run({"python3","-B","components/pi5/install_root.py",out/"layer",root});
        run({"python3","-B","builder/configure-root.py",root});
        if(board_build())install_board(true,root,out);
        else pi_ntsync(root);
        run({"bash","components/omarchy/prepare-v3dv.sh",dir/"vulkan.pkg.tar.xz",out/"omarchy",out/"v3dv"});
        auto repo=fs::current_path();
        fs::current_path(out);
        run({"sha256sum","-c",repo/"components/omarchy/sources/v3dv-files.sha256"});
        fs::current_path(repo);
        fs::create_directories(root/"usr/lib/command-os/omarchy");
        run({"cp","-a",out/"v3dv",root/"usr/lib/command-os/omarchy/v3dv"});
    } else {
        auto units=root/"etc/systemd/system";
        for(auto unit:{"jupiter-biosupdate.service","jupiter-controller-update.service","jupiter-fan-control.service",
            "jupiter-hibernate-disable.service","holo-boot.service","holo-cfs-debugfs-tunings.service",
            "holo-create-homedir.service","holo-dump-info.service","holo-finish-oobe-migration.service",
            "holo-fstab-repair.service","holo-install-grub.service","holo-install-steamcl.service",
            "holo-kdumpst-layer.service","holo-post-update-shutdown.service","holo-post-update.service",
            "holo-offload.target","etc.mount","home.mount","efi.mount","esp.mount","atomupd.service","rauc.service",
            "gpu-trace.service","steamos-manager.service","steamos-log-submitter.service","steamos-set-plasma-theme.service"})
            link_to("/dev/null",units/unit);
        write_text(root/"etc/hostname","command-mbp\n");
        write_text(root/"etc/machine-id","");
        fs::remove(root/"etc/os-release");
        write_text(root/"etc/os-release",vendor+"\nCOMMAND_VARIANT_ID=intel\n");
        run({"systemctl","--root",root,"set-default","multi-user.target"});
        if(board_build())install_board(false,root,out);
        initramfs(root,out);
    }
    firmware(pi,out,root,disk);
    if(compact && pi)fs::remove_all(out/"layer");
#ifdef COMMAND_OFFLINE_STEAM
    steam_cache::Tree steam_files;
    if(!pi) {
        auto data=root/"home/deck/.local/share";
        fs::create_directories(data);
        steam_files=steam_cache::prepare(dir,data/"Steam");
    }
#endif
    if(pi) {
        build_valve_helpers(dir,out,root);
        if(compact)fs::remove_all(out/"steam-runtime-tools");
        build_gamescope(dir,out,root);
        if(compact)fs::remove_all(out/"gamescope-src");
    }
    desktop(pi,root,out);
    if(compact)require(fs::space(out).available>=3ULL*1024*MiB,"insufficient compact Mesa build space");
    graphics(pi,dir,out,root);
    if(compact)
        for(auto name:{"mesa","mesa-build","clc-build","mesa-build32","compat","v3dv-build"})fs::remove_all(out/name);
    check_runtime(pi,root);
    if(board_build())board_hashes(pi,root,out,false);
    if(compact) {
        run({"umount",embedded});
        require(fs::remove(embedded),"cannot release capsule placeholder");
        run({"sync","-f",root});
        run({"sync","-f",out});
        auto needed=fs::file_size(capsule)+512*MiB;
        require(fs::space(out).available>=needed && fs::space(root).available>=needed,
                "insufficient space to embed Omarchy");
        install(capsule,embedded);
        verify(embedded,r.capsule);
    }
    // The Intel /usr/bin/steam symlink is absolute inside the new image.
    if (!pi) require(fs::read_symlink(root/"usr/bin/steam")=="/usr/bin/steam-jupiter","Intel Steam link");
    for(auto file:{pi?"usr/bin/steam":"usr/bin/steam-jupiter","usr/bin/kwin_wayland","usr/bin/plasmashell","usr/bin/gamescope",
        "usr/bin/command-omarchy-session","usr/local/bin/command-os-session","usr/local/bin/command-release",
        "usr/local/bin/command-update","etc/systemd/system/command-gaming@.service",
        "etc/systemd/system/command-desktop-switch@.service","etc/systemd/system/command-omarchy-console.service"})
        require(fs::is_regular_file(root/file),"missing "+string(file));
    run({"umount",root});
    mount_ro(disk,root,",offset="+to_string(offset)+",sizelimit="+to_string(root_size)+",noload");
    auto check=root/"etc/systemd/system/multi-user.target.wants"/
        (pi?"command-kde-console.service":"command-seat.service");
    require(fs::is_regular_file(check),"missing desktop after remount");
    check_profile_tools(pi,root);
    check_modes(pi,root,out);
    check_desktop_access(pi,root);
    if(pi) check_gamescope(root,out);
    if(board_build()) {
        check_board(pi,root,out);
        board_hashes(pi,root,out,true);
        if(getenv("COMMAND_REVIEW_GRAPHICS"))review_drivers(pi,root,out);
    }
    else check_kernel(pi,root,out);
#ifdef COMMAND_OFFLINE_STEAM
    if(!pi)steam_cache::readback(root/"home/deck/.local/share/Steam",steam_files,1000);
#endif
    verify(root/"var/lib/command-os/omarchy/omarchy-root.sfs",r.capsule);
    run({"umount",root});
    run({"sfdisk","--verify",disk});
    run({"sha256sum",disk},out/"checksum");
    write_text(out/"command.img.sha256",read_text(out/"checksum").substr(0,64)+"  command.img\n");
    fs::rename(disk,out/"command.img");
    cout<<"created "<<out/"command.img"<<endl;
}
