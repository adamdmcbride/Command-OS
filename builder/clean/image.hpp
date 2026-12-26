// Linux-only assembly. All writes go into a newly created regular file or
// scratch tree. The namespace releases mounts on failure and on exit.
static const Path gaming="components/gaming", mac="components/intel/macbookpro11";
static void install(Path from,Path to,string mode="0644") {
    run({"install","-Dm"+mode,from,to});
}
static void link_to(Path dest,Path link) {
    fs::create_directories(link.parent_path());
    if(fs::is_symlink(link)) fs::remove(link);
    fs::create_symlink(dest,link);
}
static void mount_ro(Path src,Path dst,string options="") {
    fs::create_directories(dst);
    run({"mount","-o","loop,ro,nosuid,nodev"+options,src,dst});
}
static void rust(Path src,Path to) {
    fs::create_directories(to.parent_path());
    run({"rustc","--edition","2021","-O","-C","strip=symbols",src,"-o",to});
}
static void cpp(Path src,Path to) {
    fs::create_directories(to.parent_path());
    run({"g++","-std=c++20","-O2","-static","-s",src,"-o",to});
}
static void overlay_permissions(Path source,Path root) {
    // The Pi installer uses copy2. A checkout made with umask 077 gives
    // root-only launchers even when the image itself is built with 022.
    for(auto& entry:fs::recursive_directory_iterator(source)) {
        auto status=entry.symlink_status();
        if(fs::is_directory(status)) continue;
        auto dest=root/entry.path().lexically_relative(source);
        require(fs::is_regular_file(status)&&fs::is_regular_file(fs::symlink_status(dest)),
                "unexpected overlay file "+dest.string());
        bool executable=(status.permissions()&fs::perms::owner_exec)!=fs::perms::none;
        fs::permissions(dest,fs::perms(executable?0755:0644));
    }
}
// Use the target updater and the same home as the desktop entry. The store
// must be created by its owner, including its first rollback generation.
static void modes_update(bool pi,Path root,vector<string> args) {
    vector<string> cmd={"env","-i","PATH=/usr/sbin:/usr/bin:/sbin:/bin",
        pi?"HOME=/home/steamos":"HOME=/home/deck","chroot","--userspec=1000:1000",
        "--groups=1000",root,"/usr/local/bin/command-update"};
    cmd.insert(cmd.end(),args.begin(),args.end());
    run(cmd);
}
static void check_modes(bool pi,Path root,Path out) {
    auto digest=read_text(out/"command-modes.sha256").substr(0,64);
    auto store=root/(pi?"home/steamos":"home/deck")/".local/share/command-modes";
    modes_update(pi,root,{"status","factory",digest});
    require(fs::is_symlink(store/"current") &&
            fs::equivalent(store/"current/command-modes",store/"releases/factory/command-modes"),
            "unexpected initial launcher selection");
    verify(store/"releases/factory/command-modes",digest);
}
static void install_modes(bool pi,Path root,Path out) {
    auto source=out/"modes/command-modes";
    auto store=root/(pi?"home/steamos":"home/deck")/".local/share/command-modes";
    const string input="/usr/local/bin/.command-modes-factory";
    auto temp=root/input.substr(1);
    require(!fs::exists(fs::symlink_status(store))&&!fs::exists(fs::symlink_status(temp)),
            "existing launcher store or staging file");
    run({"sha256sum"},out/"modes.hash",source);
    auto digest=read_text(out/"modes.hash").substr(0,64);
    verify(source,digest);
    write_text(out/"command-modes.sha256",digest+"  modes/command-modes\n");
    install(source,temp,"0644");
    modes_update(pi,root,{"stage","factory",input,digest});
    require(fs::remove(temp),"cannot remove launcher staging file");
    modes_update(pi,root,{"activate","factory",digest});
    check_modes(pi,root,out);
}
#include "gamescope.hpp"
// Install defaults only into a fresh image. The Pi keeps Plasma settings
// separate from the Omarchy configuration in the same home.
static void plasma_menu(bool pi,Path root,Path home) {
    const Path menu="/etc/xdg/menus/plasma-applications.menu";
    auto fallback=home/(pi?".config/command-kde":".config")/"menus/applications.menu";
    require(fs::is_regular_file(fs::symlink_status(root/menu.relative_path())),"Plasma menu missing");
    if(!fs::exists(fs::symlink_status(fallback))) link_to(menu,fallback);
    const Path entry="applications/org.kde.foreground-booster.desktop";
    auto vendor=root/"usr/share"/entry, local=home/".local/share"/entry;
    if(!fs::is_regular_file(fs::symlink_status(vendor)) || fs::exists(fs::symlink_status(local))) return;
    auto text=read_text(vendor);
    const string header="[Desktop Entry]\n";
    require(text.starts_with(header),"unexpected Foreground Booster entry");
    auto group=text.substr(0,text.find("\n["));
    string defaults;
    if(group.find("\nIcon=")==string::npos &&
       fs::is_regular_file(root/"usr/share/icons/breeze/preferences/32/preferences-system-performance.svg"))
        defaults+="Icon=preferences-system-performance\n";
    if(group.find("\nCategories=")==string::npos) defaults+="Categories=System;\n";
    if(!defaults.empty()) write_text(local,text.insert(header.size(),defaults));
}
static void desktop(bool pi,Path root,Path out) {
    const auto units=root/"etc/systemd/system", local=root/"usr/local", bin=local/"bin";
    const auto home=root/(pi?"home/steamos":"home/deck");
    auto seat=pi?"command-kde-console.service":"command-seat.service";
    auto omni="command-omarchy-console.service";
    auto first="command-os-first-user.service";
    auto sessions=gaming/"pi5/sessions";
    auto om=Path("components/omarchy/files");
    auto run_dir=mac/"run";
    fs::create_directories(home);
    fs::permissions(home,fs::perms::owner_all);
    if(pi) {
        run({"python3","-B",gaming/"install-overlay.py",root,"--backend","gamescope"});
        overlay_permissions(gaming/"overlay",root);
        install(sessions/seat,units/seat);
        for(auto helper:{"command-kde-inner.path","command-kde-inner.service"})
            install(sessions/helper,units/helper);
        auto display=Path("command-kde-console.service.d/20-display.conf");
        install(sessions/display,units/display);
        run({"bash","components/omarchy/install-integration.sh",root});
        install("builder/clean/command-omarchy-console.service",units/omni);
        write_text(units/"command-desktop-switch@omarchy.service.d/50-controller.conf",
            "[Unit]\nAssertFileIsExecutable=/usr/local/bin/command-os-session\n"
            "AssertFileIsExecutable=/usr/local/bin/command-os-graphics\n"
            "AssertFileIsExecutable=/usr/bin/python3\n"
            "AssertPathExists=/opt/command-os/graphics/env.sh\n");
        write_text(home/".config/command-kde/kwinoutputconfig.json","[]\n");
        install(gaming/"pi5/audio/99-command-pi5-audio.conf",home/".config/wireplumber/wireplumber.conf.d/99-command-pi5-audio.conf");
        install("components/mesa/deckard-27/integration/command-os-graphics",bin/"command-os-graphics","0755");
        cpp(gaming/"quiet/command-game-quiet.cpp",bin/"command-game-quiet");
        install(gaming/"quiet/61-command-game-quiet.rules",root/"etc/polkit-1/rules.d/61-command-game-quiet.rules");
        write_text(local/"lib/command-os/switch.env",pi_switch_settings());
    } else {
        cpp(run_dir/"stage-desktop.cpp",out/"stage-desktop");
        run({out/"stage-desktop",out/"desktop","g++"});
        auto tree=out/"desktop/command-run",runtime=root/"usr/lib/command-runtime";
        run({"cp","-a",tree/"command-os",runtime});
        // The boot-file variant bind mounts the two launchers over older
        // disk versions. A new root gets the launchers directly.
        for(auto& entry:fs::recursive_directory_iterator(tree/"systemd"))
            if(entry.path().extension()==".mount") fs::remove(entry.path());
        for(auto d:{"systemd","polkit-1","environment.d"})
            run({"cp","-a",tree/d,root/"etc/"});
        install(runtime/"bin/command-os-session",bin/"command-os-session","0755");
        link_to("/usr/local/bin/command-game-profile",runtime/"bin/command-game-profile");
        install(runtime/"bin/command-omarchy-session",root/"usr/bin/command-omarchy-session","0755");
        install(mac/"command-seat.service",units/seat);
        cpp(mac/"cooling/fan.cpp",runtime/"bin/command-cooling");
        install(mac/"cooling/command-cooling.service",units/"command-cooling.service");
        write_text(root/"etc/tmpfiles.d/command-runtime.conf",
            "L /run/command-os - - - - /usr/lib/command-runtime\n"
            "L /run/command-cooling - - - - /usr/lib/command-runtime/bin/command-cooling\n");
        link_to("../command-cooling.service",units/"multi-user.target.wants/command-cooling.service");
        install(gaming/"overlay/etc/systemd/system"/first,units/first);
        install(gaming/"overlay/usr/local/lib/command-os/first-user",local/"lib/command-os/first-user","0755");
        install(mac/"90-command-disks.rules",root/"etc/udev/rules.d/90-command-disks.rules");
    }
    for(auto u:{"opt-commandos-omarchy-media.mount","opt-commandos-omarchy-root.mount","opt-commandos-omarchy-root.automount"})
        install(om/u,units/u);
    for(auto d:{"media","root"}) fs::create_directories(root/"opt/commandos/omarchy"/d);
    link_to("../opt-commandos-omarchy-root.automount",units/"multi-user.target.wants/opt-commandos-omarchy-root.automount");
    for(string u:{seat,omni})
        write_text(units/(u+".d")/"10-first-login.conf",
            "[Unit]\nRequires=command-os-first-user.service\nAfter=command-os-first-user.service\n"
            "Conflicts=getty@tty1.service\nBefore=getty@tty1.service\n");
    link_to("../"+string(seat),units/"multi-user.target.wants"/seat);
    link_to("/dev/null",units/"getty@tty1.service");
    auto modes=out/"modes";
    run({"cmake","-S",gaming/"modes","-B",modes,"-DBUILD_TESTING=OFF",
         "-DCOMMAND_SESSION_TOOLS=ON","-DCMAKE_BUILD_TYPE=Release"});
    run({"cmake","--build",modes,"--target","command-modes","build-game-profile",
         "command-vulkan-check","--parallel","2"});
    for(auto tool:{"command-game-profile","command-vulkan-check"})
        install(modes/tool,bin/tool,"0755");
    install(gaming/"modes/user"/(pi?"":"macbookpro11")/"command-modes.desktop",
            home/".local/share/applications/command-modes.desktop");
    plasma_menu(pi,root,home);
    run({"chown","-Rh","1000:1000",home});
    rust("components/release/main.rs",bin/"command-release");
    rust(gaming/"updates/main.rs",bin/"command-update");
    install_modes(pi,root,out);
}
#include "provider.hpp"
static void providers(bool pi,Path prefix) {
    // Use absolute paths even when a compositor doesn't inherit the caller's
    // library search path. System services also resolve through the host cache.
    const string libs="/opt/command-os/graphics/lib";
    // Keep EGL, GLX and dri_gbm byte-identical. Rewriting ELF segments can
    // make ldconfig reject the i686 front ends. The target cache supplies
    // the host dependencies, and the Omarchy wrapper selects its own paths.
    auto qualify=[&](Path path,string library){
        auto manifest=read_text(path);
        auto name="\""+library+"\"";
        auto pos=manifest.find(name);
        require(pos!=string::npos&&manifest.find(name,pos+name.size())==string::npos,
                "unexpected library in "+path.string());
        // Intel's two ELF loaders must resolve the same soname in their
        // own ABI. A hardcoded 64-bit library breaks the 32-bit Steam client.
        if(pi) {
            manifest.insert(pos+1,libs+"/");
            write_text(path,manifest);
        }
    };
    qualify(prefix/"share/glvnd/egl_vendor.d/50_mesa.json","libEGL_mesa.so.0");
    auto driver=string(pi?"broadcom":"intel_hasvk");
    qualify(prefix/"share/vulkan/icd.d"/(driver+"_icd.json"),"libvulkan_"+driver+".so");
}
static void display_sdk(Path out,Path root,Path metadata,bool compat) {
    auto sdk=out/(compat?"display-sdk32":"display-sdk");
    auto display=read_text(out/"omarchy/usr/lib/pkgconfig/libdisplay-info.pc");
    auto pos=display.find("prefix=/usr\n");
    require(pos!=string::npos&&display.find("Version: 0.3.0")!=string::npos,"unexpected display SDK");
    display.replace(pos,11,"prefix="+sdk.string());
    fs::create_directories(sdk/"include");
    run({"cp","-a",out/"omarchy/usr/include/libdisplay-info",sdk/"include/"});
    install(root/(compat?"usr/lib32":"usr/lib")/"libdisplay-info.so.3",sdk/"lib/libdisplay-info.so.3");
    link_to("libdisplay-info.so.3",sdk/"lib/libdisplay-info.so");
    write_text(metadata/"libdisplay-info.pc",display);
}
// Arch multilib and Debian multiarch keep their i686 metadata in different
// places. Select one complete tree, never the native x86-64 search path.
static string intel_pkgconfig(Path root) {
    for(string dir:{"/usr/lib32/pkgconfig","/usr/lib/i386-linux-gnu/pkgconfig"}) {
        auto metadata=root/dir.substr(1);
        if(fs::is_regular_file(metadata/"libdrm.pc") &&
           fs::is_regular_file(metadata/"wayland-client.pc") &&
           fs::is_regular_file(metadata/"xcb.pc")) return dir;
    }
    throw runtime_error("install 32-bit libdrm, Wayland and XCB development files for Intel Mesa");
}
static void intel_compat(vector<string> args,Path out,Path root) {
    auto build=out/"mesa-build32", stage=out/"compat", cross=out/"i686.ini";
    write_text(cross,
        "[binaries]\nc = ['gcc', '-m32']\ncpp = ['g++', '-m32']\nar = 'ar'\nstrip = 'strip'\n"
        "pkg-config = 'pkg-config'\n[properties]\nneeds_exe_wrapper = true\n"
        "pkg_config_libdir = ['"+intel_pkgconfig("/")+"', '/usr/share/pkgconfig']\n"
        "[host_machine]\nsystem = 'linux'\ncpu_family = 'x86'\ncpu = 'i686'\nendian = 'little'\n");
    auto metadata=out/"protocols32";
    install(out/"protocols/wayland-protocols.pc",metadata/"wayland-protocols.pc");
    display_sdk(out,root,metadata,true);
    require(!setenv("PKG_CONFIG_PATH",metadata.c_str(),1),"32-bit pkg-config");
    args.at(2)=build;
    for(auto& arg:args) if(arg=="--libdir=lib")arg="--libdir=lib32";
    args.insert(args.end(),{"--cross-file",cross});
    run(args);
    run({"ninja","-C",build,"-j2"});
    run({"meson","install","--no-rebuild","-C",build,"--destdir",stage});
    // Preserve the shared ICD, EGL metadata and tools from the native install.
    run({"cp","-a",stage/"opt/command-os/graphics/lib32",root/"opt/command-os/graphics/"});
}
static string graphics_env(bool pi) {
    const string base="/opt/command-os/graphics/lib";
    string env=pi?"set -a\n":"";
    for(auto [key,suffix]:vector<pair<string,string>>{{"LD_LIBRARY_PATH",""},
            {"LIBGL_DRIVERS_PATH","/dri"},{"GBM_BACKENDS_PATH","/gbm"}}) {
        env+=key+"="+base+suffix;
        if(!pi)env+=":"+base+"32"+suffix;
        env+="\n";
    }
    env+="__EGL_VENDOR_LIBRARY_FILENAMES=/opt/command-os/graphics/share/glvnd/egl_vendor.d/50_mesa.json\n";
    env+="__GLX_VENDOR_LIBRARY_NAME=mesa\n";
    for(string key:{"VK_DRIVER_FILES","VK_ICD_FILENAMES"})
        env+=key+"=/opt/command-os/graphics/share/vulkan/icd.d/"+(pi?"broadcom":"intel_hasvk")+"_icd.json\n";
    if(pi)env+="set +a\n";
    return env;
}
// New Arch headers select Expat 2.9 symbols absent from the pinned SteamOS
// roots. Use Mesa's own widening wrappers on all three target ABIs. Limit
// this to the exported build trees, after the unmodified source replay.
static void steam_expat(Path src,bool pi) {
    for(auto file:{"src/util/xmlconfig.c",pi?"src/broadcom/cle/v3d_decoder.c":"src/intel/decoder/intel_decoder.c"}) {
        auto text=read_text(src/file);
        const string check="XML_MAJOR_VERSION == 2 && XML_MINOR_VERSION < 9";
        auto pos=text.find(check);
        require(pos!=string::npos && text.find(check,pos+1)==string::npos &&
                text.find("XML_GetCurrentLineNumber64(p) (uint64_t) XML_GetCurrentLineNumber(p)",pos)!=string::npos,
                "review Mesa Expat compatibility in "+string(file));
        text.replace(pos,check.size(),"XML_MAJOR_VERSION == 2");
        write_text(src/file,text);
    }
}
static void build_public_mesa(bool pi,Path dir,Path out,Path root) {
    auto src=out/"mesa",build=out/"mesa-build";
    if(board_build()) {
        run({"g++","-std=c++20","builder/drivers/main.cpp","-o",out/"driver-source"});
        run({out/"driver-source",pi?"pi5":"intel",dir/"mesa-27.tar.gz",src});
        src/=pi?"pi5-gallium":"intel-joint-v";
        steam_expat(src,pi);
        if(pi)steam_expat(out/"mesa/pi5-v3dv",true);
    } else {
        fs::create_directory(src);
        run({"tar","-xf",dir/"mesa.tar.xz","--strip-components=1","-C",src});
    }
    vector<string> args={"meson","setup",build,src,"--buildtype=release","--wrap-mode=nofallback",
        "--prefix=/opt/command-os/graphics","--libdir=lib","-Db_ndebug=true",
        pi?"-Dgallium-drivers=v3d,vc4":"-Dgallium-drivers=crocus",
        pi?"-Dvulkan-drivers=broadcom":"-Dvulkan-drivers=intel_hasvk",
        "-Dplatforms=x11,wayland","-Degl=enabled","-Dgbm=enabled","-Dgles1=disabled",
        "-Dgles2=enabled","-Dglx=dri","-Dglvnd=enabled","-Dvulkan-manifest-per-architecture=false",
        "-Dllvm=disabled",
        "-Dvideo-codecs=[]","-Dtools=[]","-Dbuild-tests=false"};
    if(board_build()) {
        args.insert(args.end(),{"-Doptimization=1","-Dlibunwind=disabled","-Dvalgrind=disabled","-Dgallium-va=disabled"});
        if(!pi)args.push_back("-Dintel-elk=true");
    }
    // Both SteamOS roots use libdisplay-info.so.3. The host ABI may differ.
    // Expose only matching headers and the target library to the compiler.
    auto pc=read_text(out/"omarchy/usr/share/pkgconfig/wayland-protocols.pc");
    auto pos=pc.find("prefix=/usr\n");
    require(pos!=string::npos,"unexpected protocol prefix");
    pc.replace(pos,11,"prefix="+(out/"omarchy/usr").string());
    auto metadata=out/"protocols";
    write_text(metadata/"wayland-protocols.pc",pc);
    display_sdk(out,root,metadata,false);
    require(!setenv("PKG_CONFIG_PATH",metadata.c_str(),1),"pkg-config");
    if(!pi) {
        // Compile the shader build tools locally. Keep the host LLVM out
        // of the runtime drivers that will load on SteamOS.
        auto tools=out/"clc-build";
        auto host=args;
        host.at(2)=tools;
        for(auto& arg:host) if(arg=="-Dllvm=disabled") arg="-Dllvm=enabled";
        host.insert(host.end(),{"-Dintel-rt=disabled","-Dmesa-clc=enabled",
                                "-Dmesa-clc-bundle-headers=enabled","-Dinstall-mesa-clc=true"});
        run(host);
        run({"ninja","-C",tools,"-j2","src/compiler/clc/mesa_clc","src/compiler/spirv/vtn_bindgen2"});
        string path=(tools/"src/compiler/clc").string()+":"+(tools/"src/compiler/spirv").string()+":"+getenv("PATH");
        require(!setenv("PATH",path.c_str(),1),"compiler tools");
        args.insert(args.end(),{"-Dmesa-clc=system","-Dspirv-tools=disabled","-Dintel-rt=disabled"});
    }
    run(args);
    run({"ninja","-C",build,"-j2"});
    run({"meson","install","--no-rebuild","-C",build,"--destdir",root});
    if(pi && board_build()) {
        // The selected V3DV and Gallium trees have independent patch histories.
        auto vk=out/"v3dv-build";
        args.at(2)=vk;
        args.at(3)=out/"mesa/pi5-v3dv";
        run(args);
        const string library="src/broadcom/vulkan/libvulkan_broadcom.so";
        run({"ninja","-C",vk,"-j2",library});
        install(vk/library,root/"opt/command-os/graphics/lib/libvulkan_broadcom.so","0755");
    }
    if(!pi)intel_compat(args,out,root);
}
static void graphics(bool pi,Path dir,Path out,Path root) {
    auto prefix=root/"opt/command-os/graphics";
    if(!board_build() && pinned_mesa(pi,dir))unpack_mesa(pi,dir,prefix);
    else build_public_mesa(pi,dir,out,root);
    providers(pi,prefix);
    write_text(prefix/"env.sh",graphics_env(pi));
    system_mesa(pi,root);
    run({"chroot",root,"/usr/bin/ldconfig","-X","-i"});
}

static void check_profile_tools(bool pi,Path root) {
    auto tools=root/"usr/local/bin";
    auto launchers=pi?tools:root/"usr/lib/command-runtime/bin";
    for(auto file:{launchers/"command-play",tools/"command-game-profile",tools/"command-vulkan-check"}) {
        auto status=fs::symlink_status(file);
        require(fs::is_regular_file(status) && (status.permissions()&fs::perms::others_exec)!=fs::perms::none,
                "missing executable "+file.string());
    }
    if(!pi) require(fs::read_symlink(launchers/"command-game-profile")=="/usr/local/bin/command-game-profile",
                    "wrong Intel game profile link");
}
// Inspect the final filesystem as the login account, including absolute
// symlinks. /run is populated at boot, so check its backing tree directly.
static void check_desktop_access(bool pi,Path root) {
    string home=pi?"/home/steamos":"/home/deck";
    string tools=pi?"/usr/local/bin":"/usr/lib/command-runtime/bin";
    string lib=pi?"/usr/local/lib/command-os":"/usr/lib/command-runtime/lib";
    vector<pair<string,int>> paths={
        {home+"/.local/share/command-modes/current/command-modes",X_OK},
        {home+"/.local/share/applications/command-modes.desktop",R_OK},
        {"/opt/commandos/omarchy/root",X_OK},
        {"/opt/command-os/graphics/env.sh",R_OK},
        {pi?"/usr/lib/command-os/omarchy/omarchy-session.lua":"/usr/lib/command-runtime/omarchy/omarchy-session.lua",R_OK},
        {"/usr/bin/command-omarchy-session",X_OK},{"/usr/local/bin/command-os-session",X_OK},
        {"/usr/bin/kwin_wayland",X_OK},{"/usr/bin/plasmashell",X_OK},{"/usr/bin/gamescope",X_OK},
        {pi?"/usr/local/bin/command-os-steam":"/usr/bin/steam",X_OK},
        {tools+"/command-steam-check",X_OK},{tools+"/command-os-graphics",X_OK},
        {tools+"/command-play",X_OK},{tools+"/command-game-profile",X_OK},
        {lib+"/command-kde-shell",X_OK},{lib+"/command-gaming-session",X_OK},
        {lib+"/command-desktop-ready",X_OK}
    };
#ifdef COMMAND_OFFLINE_STEAM
    if(!pi) {
        auto steam=home+"/.local/share/Steam/";
        for(auto file:{"steam.sh","steamrt64/steam","steamrt64/steamwebhelper"})
            paths.emplace_back(steam+file,R_OK|X_OK);
        for(auto file:{"steam_client_steamrt64.installed","steam_client_steamdeck_stable_steamrt64.installed"})
            paths.emplace_back(steam+"package/"+file,R_OK);
    }
#endif
    if(pi) {
        paths.emplace_back(pi_scope+"/gamescope",X_OK);
        paths.emplace_back(pi_scope+"/scripts/00-gamescope/common/util.lua",R_OK);
        paths.emplace_back(valve_dir+"/bin/steam-runtime-launch-client",X_OK);
        paths.emplace_back(valve_dir+"/bin/steam-runtime-launcher-service",X_OK);
        paths.emplace_back(valve_dir+valve_exec+"aarch64-linux-gnu-exec",X_OK);
        paths.emplace_back(lib+"/switch.env",R_OK);
    }
    pid_t pid=fork();
    require(pid>=0,"desktop access check fork");
    if(!pid) {
        if(chroot(root.c_str()) || chdir("/") || setgroups(0,nullptr) || setgid(1000) || setuid(1000))
            _exit(125);
        for(size_t i=0;i<paths.size();++i)
            if(access(paths[i].first.c_str(),paths[i].second)) _exit(int(i)+1);
        _exit(0);
    }
    int status;
    while(waitpid(pid,&status,0)<0) if(errno!=EINTR) throw runtime_error("waitpid");
    require(WIFEXITED(status)&&size_t(WEXITSTATUS(status))<=paths.size(),"cannot check desktop access as UID 1000");
    if(int index=WEXITSTATUS(status))
        throw runtime_error("desktop account cannot access "+paths[index-1].first);
}
static void check_runtime(bool pi,Path root) {
    check_profile_tools(pi,root);
    const string loader=pi?"/usr/lib/ld-linux-aarch64.so.1":"/usr/lib/ld-linux-x86-64.so.2";
    const string libs="/opt/command-os/graphics/lib";
    for(auto suffix:{"","32"}) {
        if(pi && *suffix)continue;
        const string ld=*suffix?"/usr/lib32/ld-linux.so.2":loader;
        for(string file:{pi?"/libvulkan_broadcom.so":"/libvulkan_intel_hasvk.so",
            "/libEGL_mesa.so.0","/libGLX_mesa.so.0","/libgbm.so.1","/gbm/dri_gbm.so",
            pi?"/dri/v3d_dri.so":"/dri/crocus_dri.so"})
            run({"chroot",root,ld,"--list",libs+suffix+file});
        if(!pi) {
            string arch=*suffix?"x86":"x86_64";
            auto json=root/"usr/share/vulkan/implicit_layer.d"/("VkLayer_FROG_gamescope_wsi."+arch+".json");
            auto wsi="/usr/lib"s+suffix+"/libVkLayer_FROG_gamescope_wsi_"+arch+".so";
            require(read_text(json).find("\"library_path\": \""+wsi+"\"")!=string::npos,
                    "unexpected Gamescope Vulkan layer for "+arch);
        }
        auto probe="/opt/command-os/graphics/check-loader"s+suffix;
        auto binary=root/probe.substr(1);
        require(!fs::exists(fs::symlink_status(binary)),"unexpected graphics probe");
        vector<string> compiler={"g++","-std=c++20","-O2"};
        if(!pi)compiler.push_back(*suffix?"-m32":"-m64");
        compiler.insert(compiler.end(),{"builder/clean/intel-loader.cpp","-ldl","-o",binary});
        run(compiler);
        run({"env","-i","PATH=/usr/sbin:/usr/bin:/sbin:/bin","chroot","--userspec=1000:1000",root,ld,probe});
        require(fs::remove(binary),"failed to remove graphics probe");
    }
    for(auto file:{pi?"/home/steamos/.local/share/command-modes/current/command-modes":
                    "/home/deck/.local/share/command-modes/current/command-modes",
                    "/usr/local/bin/command-release","/usr/local/bin/command-update",
                    "/usr/local/bin/command-game-profile","/usr/local/bin/command-vulkan-check"})
        run({"chroot",root,loader,"--list",file});
}
