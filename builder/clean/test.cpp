// Run unprivileged in a temporary folder on Linux. No device or mount needed.
#define main builder_main
#include "main.cpp"
#undef main
template<class F> static void refused(F test) {
    try { test(); } catch(const runtime_error&) { return; }
    throw runtime_error("invalid fixture accepted");
}
static void menu_checks(Path root) {
    auto pi=root/"home/steamos", mac=root/"home/deck";
    auto menu=root/"etc/xdg/menus/plasma-applications.menu";
    auto app=Path("applications/org.kde.foreground-booster.desktop");
    auto target=mac/".local/share"/app;
    refused([&]{plasma_menu(true,root,pi);});
    write_text(menu,"<Menu/>");
    plasma_menu(true,root,pi);
    auto fallback=pi/".config/command-kde/menus/applications.menu";
    require(fs::read_symlink(fallback)=="/etc/xdg/menus/plasma-applications.menu" &&
            !fs::exists(pi/".config/menus") && !fs::exists(pi/".local/share"/app),"Pi menu isolation");
    string entry="[Desktop Entry]\nName=Foreground Booster\nExec=/usr/bin/foreground_booster\n"
                 "[Desktop Action Extra]\nIcon=other\n";
    write_text(root/"usr/share"/app,entry);
    write_text(root/"usr/share/icons/breeze/preferences/32/preferences-system-performance.svg","svg");
    plasma_menu(false,root,mac);
    auto result=read_text(target);
    require(result.starts_with("[Desktop Entry]\nIcon=preferences-system-performance\nCategories=System;\n") &&
            result.ends_with(entry.substr(16)) && read_text(root/"usr/share"/app)==entry,"Intel icon fallback");
    auto dest=mac/".config/menus/applications.menu";
    fs::remove(dest);
    fs::create_symlink("custom.menu",dest);
    write_text(target,"custom");
    plasma_menu(false,root,mac);
    require(read_text(target)=="custom" && fs::read_symlink(dest)=="custom.menu","preserve custom menu");
    fs::remove(target);
    write_text(root/"usr/share"/app,"[Desktop Entry]\nIcon=vendor\nCategories=Utility;\n");
    plasma_menu(false,root,mac);
    require(!fs::exists(target),"vendor icon already present");
}
static void kernel_checks(Path tmp) {
    const string guard="XML_MAJOR_VERSION == 2 && XML_MINOR_VERSION < 9";
    for(bool pi:{true,false}) {
        auto src=tmp/(pi?"v3d":"crocus");
        auto decoder=src/(pi?"src/broadcom/cle/v3d_decoder.c":"src/intel/decoder/intel_decoder.c");
        auto config=src/"src/util/xmlconfig.c";
        for(auto file:{config,decoder})
            write_text(file,"#if "+guard+"\n# define XML_GetCurrentLineNumber64(p) (uint64_t) XML_GetCurrentLineNumber(p)\n#endif\n");
        steam_expat(src,pi);
        for(auto file:{config,decoder})
            require(read_text(file).starts_with("#if XML_MAJOR_VERSION == 2\n"),"wrong Expat ABI");
        refused([&]{steam_expat(src,pi);});
    }
    auto package=tmp/"board";
    write_text(package/"release",board_release(true)+"\n");
    write_text(package/"source","wrong tree\n");
    refused([&]{board_identity(false,package);});
    refused([&]{board_identity(true,package);});
    for(auto name:{"config","linux","module"})write_text(package/name,"sample");
    auto cwd=fs::current_path();
    fs::current_path(package);
    run({"sha256sum","config","linux","module","release","source"},"SHA256SUMS");
    fs::current_path(cwd);
    board_inventory(package,tmp);
    fs::remove(tmp/"kernel.sha256");
    write_text(package/"linux","substituted");
    refused([&]{board_inventory(package,tmp);});
    fs::create_symlink("config",package/"link");
    refused([&]{board_inventory(package,tmp);});
    auto kernel=tmp/"linux";
    string bytes(1024,'\0');
    bytes.replace(514,4,"HdrS");
    bytes[526]=32;
    bytes[527]=1;
    bytes.replace(800,11,"7.2.15-test");
    write_text(kernel,bytes);
    auto version=intel_release(kernel);
    require(version=="7.2.15-test","wrong kernel offset");
    module_release(version,"i915","i915\n",version+" SMP preempt");
    refused([&]{module_release(version,"i915","i915\n",version+"2 SMP");});
    refused([&]{module_release(version,"ntsync","ntsync\n","");});
    refused([&]{module_release(version,"ntsync","uinput\n",version+" SMP preempt");});
    for(auto changed:{514,527,800}) {
        auto bad=bytes;
        bad[changed]='/';
        write_text(kernel,bad);
        refused([&]{intel_release(kernel);});
    }
    write_text(kernel,bytes.substr(0,805));
    refused([&]{intel_release(kernel);});
    auto cfg=tmp/"usr/share/doc/command-os-pi5/kernel.config";
    auto load=tmp/"usr/lib/modules-load.d";
    write_text(load/"hid-preload.conf","# controllers\nhid-playstation\nhid_nintendo\n");
    require(preload(tmp,"hid-preload.conf")==vector<string>{"hid_playstation","hid_nintendo"},
            "wrong controller modules");
    write_text(cfg,"\nCONFIG_NTSYNC=y\n");
    write_text(load/"ntsync.conf","ntsync\n");
    refused([&]{pi_ntsync(tmp);});
    write_text(cfg,"\n# CONFIG_NTSYNC is not set\n");
    write_text(load/"ntsync.conf","ntsync\nother\n");
    refused([&]{pi_ntsync(tmp);});
    write_text(load/"ntsync.conf","ntsync\n");
    pi_ntsync(tmp);
    require(preload(tmp,"ntsync.conf").empty() && read_text(load/"ntsync.conf")=="ntsync\n",
            "Pi NTsync mask");
    refused([&]{pi_ntsync(tmp);});
}
int main(int argc,char **argv) try {
    require(argc==2,"supply a new temporary directory");
    auto tmp=fs::absolute(argv[1]);
    require(fs::create_directory(tmp),"existing directory");
    kernel_checks(tmp/"kernel");
    run({"bash","-n","builder/verify-boot.sh"});
    require(read_text("builder/verify-boot.sh").find("COMMAND-OS-BOOT-CHECK PASS")!=string::npos,
            "missing Pi boot verifier");
    const auto intel=release(false);
    const string prefix="https://holo-images.steamos.cloud/steamdeck/20261217.1/steamdeck-20261217.1-3.9.10";
    require(intel.store==prefix+".castr" && intel.files.at(0).url==prefix+".raucb" &&
            intel.files.at(1).url=="https://iso.omarchy.org/omarchy-4.6.3-x86.iso","mixed Intel inputs");
    auto vendor=tmp/"vendor",etc=vendor/"etc/os-release",usr=vendor/"usr/lib/os-release";
    string frame="ID=steamos\nBUILD_ID=20261201.6121205\n";
    string deck="ID=\"steamos\"\nBUILD_ID=20261217.1";
    write_text(usr,frame);
    write_text(etc,deck);
    require(vendor_release(vendor,true)==frame && vendor_release(vendor,false)==deck,"vendor selection");
    for(auto invalid:{deck+"0",deck+"\nBUILD_ID=20261217.1",string("ID=arch\nBUILD_ID=20261217.1"),
                      string("ID=steamos\nBUILD_ID=20261208.2")}) {
        write_text(etc,invalid);
        refused([&]{vendor_release(vendor,false);});
    }
    fs::remove(etc);
    fs::create_symlink("/usr/lib/os-release",etc);
    refused([&]{vendor_release(vendor,false);});
    write_text(usr,deck);
    require(vendor_release(vendor,false)==deck,"vendor fallback");
    for(string unit:{"command-kde-console.service","command-kde-inner.service"}) {
        auto config=read_text("components/gaming/pi5/sessions/"+unit);
        require(config.find("QT_QUICK_BACKEND=software")==string::npos &&
                config.find("QSG_RHI_BACKEND=opengl")!=string::npos,"software Pi Qt Quick default");
    }
    require(read_text(mac/"run/tree/systemd/system/command-seat.service.d/50-command-kde.conf")
            .find("ExecStart=/usr/bin/setpriv --inh-caps=-wake_alarm --ambient-caps=-wake_alarm ")!=string::npos,
            "Intel Steam inherited wake alarm");
    menu_checks(tmp/"menu");
    auto host=tmp/"builder";
    auto lib=host/"usr/lib/pkgconfig",arch=host/"usr/lib32/pkgconfig";
    auto multi=host/"usr/lib/i386-linux-gnu/pkgconfig";
    for(auto file:{"libdrm.pc","wayland-client.pc","xcb.pc"})write_text(lib/file,"native");
    refused([&]{intel_pkgconfig(host);});
    write_text(arch/"libdrm.pc","arch");
    write_text(multi/"wayland-client.pc","multiarch");
    write_text(multi/"xcb.pc","multiarch");
    refused([&]{intel_pkgconfig(host);});
    write_text(multi/"libdrm.pc","multiarch");
    require(intel_pkgconfig(host)=="/usr/lib/i386-linux-gnu/pkgconfig","multiarch paths");
    write_text(arch/"wayland-client.pc","arch");
    write_text(arch/"xcb.pc","arch");
    require(intel_pkgconfig(host)=="/usr/lib32/pkgconfig","Arch multilib paths");
    constexpr uintmax_t GiB=1024*MiB;
    check_capacity(false,32*GiB,"");
    refused([&]{check_capacity(false,32*GiB-1,"btrfs rw,compress-force=zstd:3");});
    check_capacity(true,15*GiB,"btrfs rw,noatime,compress-force=zstd:3,ssd\n");
    check_capacity(true,15*GiB,"btrfs rw,compress-force=zstd\n");
    refused([&]{check_capacity(true,15*GiB-1,"btrfs rw,compress-force=zstd:3");});
    for(string info:{"","ext4 rw,compress-force=zstd:3","btrfs rw,compress=zstd:3",
                     "btrfs rw,nocompress","btrfs rw,compress-force=zstd2",
                     "btrfs rw,compress-force=lzo","btrfs rw,subvol=/compress-force=zstd"})
        refused([&]{check_capacity(true,32*GiB,info);});
    for(bool pi:{false,true}) {
        auto fixture=tmp/(pi?"provider-pi":"provider-intel");
        auto prefix=fixture/"opt/command-os/graphics";
        auto path=prefix/"share/vulkan/icd.d"/(pi?"broadcom_icd.json":"intel_hasvk_icd.json");
        auto system=fixture/"etc/vulkan/icd.d"/(pi?"command-broadcom.json":"command-hasvk.json");
        auto old=fixture/"usr/share/vulkan/icd.d";
        auto pack=fixture/mesa_bundle_name(pi);
        write_text(pack,"unverified");
        refused([&]{pinned_mesa(pi,fixture);});
        fs::remove(pack);
        fs::create_symlink("absent",pack);
        refused([&]{pinned_mesa(pi,fixture);});
        write_text(path,"\"libvulkan_incorrect.so\"");
        refused([&]{system_mesa(pi,fixture);});
        write_text(path,pi?"\"/opt/command-os/graphics/lib/libvulkan_broadcom.so\"":"\"libvulkan_intel_hasvk.so\"");
        write_text(old/"target.json",pi?"libvulkan_broadcom.so":"libvulkan_intel_hasvk.so");
        write_text(old/"unrelated.json","untouched");
        write_text(fixture/"etc/ld.so.conf","include /etc/ld.so.conf.d/*.conf\n");
        system_mesa(pi,fixture);
        require(read_text(system)==read_text(path) && read_text(old/"unrelated.json")=="untouched" &&
                !fs::exists(old/"target.json") && fs::exists(prefix/"original/usr/share/vulkan/icd.d/target.json"),
                "system ICD selection");
        refused([&]{system_mesa(pi,fixture);});
        auto gbm=fixture/"backend";
        write_text(gbm,"same same");
        refused([&]{replace_constant(gbm,"same","test");});
        refused([&]{replace_constant(gbm,"not found","test");});
        require(read_text(gbm)=="same same","corrupt backend accepted");
        auto env=graphics_env(pi);
        const string base="/opt/command-os/graphics/lib";
        for(string path:{"","/dri","/gbm"})
            require(env.find("="+base+path+(pi?"":":"+base+"32"+path)+"\n")!=string::npos,"wrong ABI search path");
        require((env.find("lib32")==string::npos)==pi && env.starts_with("set -a\n")==pi,
                "wrong graphics environment for platform");
        auto out=tmp/(pi?"pi5":"intel");
        auto r=release(pi);
        auto copies=[&](const Asset& asset) {
            return count_if(r.files.begin(),r.files.end(),[&](const auto& file){return asset.name==file.name;});
        };
        for(auto& file:r.files)require(copies(file)==1,"duplicate download "+file.name);
        require(gamescope_sources().size()==9 && copies(valve_helpers())==int(pi),"Steam helpers on wrong platform");
        for(auto& s:gamescope_sources())
            require(copies(s.archive)==int(pi),"Gamescope download on wrong platform");
        if(pi) {
            require(pi_switch_settings().find("COMMAND_GAMING_BASE=/usr/local/lib/command-os/gamescope\n")!=string::npos &&
                    pi_switch_settings().find("COMMAND_GAMESCOPE=/usr/local/lib/command-os/gamescope/gamescope\n")!=string::npos,
                    "missing Pi Gamescope settings");
            refused([&]{check_gamescope(tmp,tmp);});
        }
        for(auto& a:r.files) require(a.url.starts_with("https://")&&a.sha.size()==64,"bad pin "+a.name);
        auto disk=out/"test.img",root=out/"root";
        umask(pi?0077:0000);
        prepare_workspace(out);
        fs::create_directories(root/"opt/commandos/omarchy");
        write_text(root/"opt/commandos/example","fixture");
        require((fs::status(out).permissions()&fs::perms::all)==fs::perms::owner_all,
                "workspace is not private");
        require((fs::status(root/"opt/commandos").permissions()&fs::perms::others_exec)!=fs::perms::none &&
                (fs::status(root/"opt/commandos/example").permissions()&fs::perms::others_read)!=fs::perms::none,
                "desktop user cannot read system files");
        auto tools=root/"usr/local/bin";
        auto launchers=pi?tools:root/"usr/lib/command-runtime/bin";
        for(auto f:{launchers/"command-play",tools/"command-game-profile",tools/"command-vulkan-check"}) {
            write_text(f,"fixture");
            fs::permissions(f,fs::perms::others_exec,fs::perm_options::add);
        }
        if(!pi) link_to("/usr/local/bin/command-game-profile",launchers/"command-game-profile");
        check_profile_tools(pi,root);
        fs::remove(tools/"command-vulkan-check");
        bool missing=false;
        try {check_profile_tools(pi,root);} catch(const runtime_error&){missing=true;}
        require(missing,"accepted missing Vulkan probe");
        partition(pi,out,disk);
        if(pi) {
            auto layer=out/"layer";
            write_text(layer/"fat-files/cmdline.txt","root=PARTUUID=434d4435-02\n");
            write_text(layer/"boot.fat","");
            fs::resize_file(layer/"boot.fat",256*MiB);
            run({"mformat","-F","-i",layer/"boot.fat","::"});
        } else {
            for(auto p:{"usr/lib/systemd/boot/efi/systemd-bootx64.efi","boot/vmlinuz-linux-neptune-72",
                    "boot/command-initramfs.img"}) write_text(root/p,"fixture\n");
        }
        firmware(pi,out,root,disk);
        run({"mcopy","-i",disk.string()+"@@4194304",pi?"::/cmdline.txt":"::/loader/entries/command.conf",out/"entry"});
        auto entry=read_text(out/"entry");
        require(entry.find(pi?"command.kde=1":"command.desktop=1")!=string::npos,"seat condition");
        if(!pi) require(entry.find(read_text(out/"uuid").substr(0,36))!=string::npos,"UUID mismatch");
        run({"sfdisk","--verify",disk});
        // Keep the extracted boot entry and tiny fixtures for inspection.
        // The copy of the Pi FAT alone can occupy 256 MiB per passing run.
        require(fs::remove(disk) && fs::remove(out/"boot.fat"),"layout cleanup");
        if(pi) require(fs::remove(out/"layer/boot.fat"),"Pi layer cleanup");
    }
    auto source=tmp/"source",image_root=tmp/"installed";
    for(auto name:{"bin/launcher","etc/config"}) {
        write_text(source/name,"test");
        fs::permissions(source/name,fs::perms(string(name)=="bin/launcher"?0700:0600));
        fs::create_directories((image_root/name).parent_path());
        fs::copy_file(source/name,image_root/name);
    }
    overlay_permissions(source,image_root);
    require((fs::status(image_root/"bin/launcher").permissions()&fs::perms::all)==fs::perms(0755) &&
            (fs::status(image_root/"etc/config").permissions()&fs::perms::all)==fs::perms(0644) &&
            (fs::status(source/"bin/launcher").permissions()&fs::perms::all)==fs::perms(0700),
            "private checkout modes leaked into image or source changed");
    write_text(tmp/"bad","wrong");
    auto example=tmp/"alternate";
    write_text(example,"abc");
    const string abc="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    const Asset mirror{"sample",abc,"primary",{},{"secondary","last"}};
    vector<string> attempts;
    auto transfer=[&](const string& url,Path part) {
        attempts.push_back(url);
        require(!fs::exists(part),"previous transfer left bytes");
        write_text(part,url=="last"?"abc":"ab");
        if(url!="last") throw runtime_error("interrupted transfer");
    };
    asset_file(mirror,tmp,true,transfer);
    asset_file(mirror,tmp,false,transfer);
    asset_file(mirror,tmp,true,transfer);
    require(attempts==vector<string>{"primary","secondary","last"} &&
            read_text(tmp/mirror.name)=="abc","mirror order or cache reuse");
    fs::remove(tmp/mirror.name);
    attempts.clear();
    refused([&]{asset_file(mirror,tmp,true,[&](string url,Path part) {
        attempts.push_back(url);write_text(part,"bad");
    });});
    refused([&]{asset_file(mirror,tmp,true,transfer);});
    require(attempts==vector<string>{"primary"} && !fs::exists(tmp/mirror.name) &&
            read_text(tmp/"sample.partial")=="bad","reused unverified bytes");
    auto pin=release(true).root;
    verify(example,pin,{abc});
    verify(example,pin,{pin,abc});
    refused([&]{verify(example,pin,{pin});});
    refused([&]{verify(example,abc,{"invalid"});});
    refused([&]{verify(tmp/"bad",pin,{abc});});
    for(auto file:{"bad","missing","link"}) {
        if(string(file)=="link") link_to("bad",tmp/"link");
        bool refused=false;
        try {cached(tmp/file,release(true).root,{},false);} catch(const runtime_error&){refused=true;}
        require(refused,"invalid input accepted");
    }
    cout<<"PASS sparse GPT/MBR, boot flags, UUID, missing, modified and symlink inputs\n";
    return 0;
} catch(const exception& e) {cerr<<e.what()<<'\n';return 1;}
