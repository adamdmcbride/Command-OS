// The package is built from this checkout in the disposable builder.
// SHA256SUMS covers transport and installation. It is not a trust anchor.
static string board_release(bool pi) {
    return pi?"7.4.0-rc6-command-pi5-r28-public":"7.4.0-rc7-command-hsw14-public";
}
static void board_identity(bool pi,Path pkg) {
    require(fs::is_directory(fs::symlink_status(pkg)) && read_text(pkg/"release")==board_release(pi)+"\n",
            "wrong board kernel release");
    require(read_text(pkg/"source")==(pi?
        "292ac9b693fa0ccb541abb54c60a8507507ce364\n66f77a139d5587ee345f7a75128764a9c45b3350\n":
        "0c2bc7e77f8a46125d6da37a048612fe7dd4be24\n28613769879e3e464ed3ad3db8c8f406bfe030ad\n"),
        "wrong patched Linux sources");
    auto config=read_text(pkg/"config");
    for(string flag:{"INITRAMFS_SOURCE=\"\"","BLK_DEV_NVME=y","EXT4_FS=y","HID_STEAM=y","INPUT_UINPUT=y",
                     pi?"COMMAND_PI_IO=y":"DRM_I915=y",pi?"DRM_V3D=y":"SENSORS_APPLESMC=y",
                     pi?"DRM_VC4=y":"SND_HDA_INTEL=y",pi?"NTSYNC=y":"NTSYNC=m"})
        require(config.find("\nCONFIG_"+flag+"\n")!=string::npos,"missing CONFIG_"+flag);
    if(!pi)require(intel_release(pkg/"linux")==board_release(false),"wrong x86 boot header");
}
static void board_inventory(Path pkg,Path out) {
    vector<string> files={"sha256sum"};
    for(auto& entry:fs::recursive_directory_iterator(pkg)) {
        auto status=entry.symlink_status();
        if(fs::is_directory(status))continue;
        require(fs::is_regular_file(status),"unexpected kernel package entry");
        if(entry.path()!=pkg/"SHA256SUMS")
            files.push_back(entry.path().lexically_relative(pkg).string());
    }
    sort(files.begin()+1,files.end());
    auto cwd=fs::current_path();
    fs::current_path(pkg);
    try { run(files,out/"kernel.sha256"); }
    catch(...) {fs::current_path(cwd);throw;}
    fs::current_path(cwd);
    require(files.size()>5 && read_text(out/"kernel.sha256")==read_text(pkg/"SHA256SUMS"),
            "kernel package inventory mismatch");
}
static void install_board(bool pi,Path root,Path out) {
    const Path pkg=getenv("COMMAND_KERNEL_PACKAGE");
    board_identity(pi,pkg);
    board_inventory(pkg,out);
    auto modules=root/"usr/lib/modules",doc=root/"usr/share/doc"/(pi?"command-os-pi5":"command-os-intel");
    auto release=board_release(pi);
    require(fs::is_directory(fs::symlink_status(modules)) &&
            !fs::exists(fs::symlink_status(modules/release)),"unexpected module layout");
    run({"cp","-R",pkg/"lib/modules"/release,modules});
    for(string name:{"config","source","release","SHA256SUMS"})install(pkg/name,doc/("kernel."+name));
    if(!pi) {
        install(pkg/"linux",root/"boot/vmlinuz-command");
        return;
    }
    require(fs::is_directory(fs::symlink_status(modules/"6.18.65+rpt-rpi-v8")),"wrong Pi donor");
    fs::remove_all(modules/"6.18.65+rpt-rpi-v8");
    auto boot=out/"board-boot";
    install(pkg/"linux",boot/"kernel8.img");
    for(auto name:{"bcm2712-d-rpi-5-b.dtb","bcm2712-rpi-5-b.dtb"})install(pkg/name,boot/name);
    install(out/"layer/fat-files/LICENCE.broadcom",boot/"LICENCE.broadcom");
    write_text(boot/"config.txt","[all]\narm_64bit=1\nkernel=kernel8.img\nupstream_kernel=1\n"
        "auto_initramfs=0\ndisable_fw_kms_setup=1\nmax_framebuffers=2\n");
    write_text(boot/"cmdline.txt","console=serial0,115200 console=tty1 root=PARTUUID=434d4435-02 "
        "rootfstype=ext4 rootwait rw init=/usr/lib/systemd/systemd cma=512M@0-1G "
        "command.omarchy=1 command.kde=1 numa=fake=8 numa_policy=interleave log_buf_len=8M\n");
}
static void board_fat(Path out,Path fat) {
    write_text(fat,"");
    fs::resize_file(fat,256ULL*1048576);
    run({"mformat","-F","-i",fat,"-v","CMDBOOT","::"});
    auto back=out/"board-readback";
    require(fs::create_directory(back),"new boot readback required");
    for(auto& f:fs::directory_iterator(out/"board-boot")) {
        auto name=f.path().filename();
        run({"mcopy","-i",fat,f.path(),"::/"});
        run({"mcopy","-i",fat,"::/"+name.string(),back/name});
        run({"cmp",f.path(),back/name});
    }
}
static void check_board(bool pi,Path root,Path out) {
    const Path pkg=getenv("COMMAND_KERNEL_PACKAGE");
    auto rel=board_release(pi);
    auto tree=root/"usr/lib/modules"/rel;
    require(fs::is_regular_file(tree/"modules.dep.bin") && fs::is_regular_file(tree/"modules.builtin"),
            "missing board module index");
    run({"diff","-qr",pkg/"lib/modules"/rel,tree});
    run({"cmp",pkg/"linux",pi?out/"board-readback/kernel8.img":out/"esp/EFI/Command/linux"});
    require(preload(root,"ntsync.conf")==vector<string>{"ntsync"},"lost NTsync preload");
    vector<string> modules={"hid_nintendo"};
    if(pi)modules.insert(modules.end(),{"brcmfmac","raspberrypi_pmic_hwmon","rpi_axi_pmu"});
    else modules.insert(modules.end(),{"ntsync","hid_playstation","rfcomm"});
    for(auto& name:modules) {
        auto file=out/("module-"+name);
        run({"modinfo","-b",root,"-k",rel,"-F","name",name},file);
        run({"modinfo","-b",root,"-k",rel,"-F","vermagic",name},file.string()+".version");
        module_release(rel,name,read_text(file),read_text(file.string()+".version"));
    }
    cout<<"Verified board kernel and modules for "<<rel<<endl;
}
static void board_hashes(bool pi,Path root,Path out,bool readback) {
    auto receipt=root/"usr/share/doc"/(pi?"command-os-pi5":"command-os-intel")/"graphics.sha256";
    auto cwd=fs::current_path();
    fs::current_path(root);
    try {
        if(readback)run({"sha256sum","-c",receipt});
        else {
            vector<string> args={"sha256sum"};
            for(string suffix:{"","32"}) {
                if(pi && !suffix.empty())continue;
                for(string lib:{"libEGL_mesa.so.0","libGLX_mesa.so.0","libgbm.so.1","gbm/dri_gbm.so",
                                pi?"dri/v3d_dri.so":"dri/crocus_dri.so",
                                pi?"libvulkan_broadcom.so":"libvulkan_intel_hasvk.so"})
                    args.push_back("opt/command-os/graphics/lib"+suffix+"/"+lib);
            }
            run(args,out/"graphics.sha256");
            install(out/"graphics.sha256",receipt);
            cout<<read_text(receipt)<<flush;
        }
    } catch(...) {fs::current_path(cwd);throw;}
    fs::current_path(cwd);
}
