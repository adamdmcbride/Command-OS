#include <sstream>
// Build with the pinned Frame compiler and system libraries. The writable
// source tree is private to the build, with no network or GPU devices.
static const string pi_scope="/usr/local/lib/command-os/gamescope";
static const string valve_dir=pi_scope+"/valve";
static const string valve_exec="/libexec/steam-runtime-tools-0/";
static const string valve_service="aarch64-linux-gnu-srt-launcher-service";
static const string valve_link="../libexec/steam-runtime-tools-0/"+valve_service;
static string pi_switch_settings() {
    return "COMMAND_GAMING_BASE="+pi_scope+"\n"
           "COMMAND_GAMESCOPE="+pi_scope+"/gamescope\n"
           "COMMAND_STEAM=/usr/local/bin/command-os-steam\n";
}
static void frame_run(Path vendor,Path src,vector<string> cmd,bool writable=true) {
    vector<string> args={"bwrap","--unshare-net","--unshare-pid","--unshare-ipc","--unshare-uts",
        "--die-with-parent","--clearenv","--ro-bind",vendor,"/","--perms","1777","--tmpfs","/tmp","--dev","/dev",
        "--proc","/proc",writable?"--bind":"--ro-bind",src,"/tmp/source","--chdir","/tmp/source",
        "--setenv","HOME","/tmp","--setenv","PATH","/usr/bin","--","/usr/bin/setpriv",
        "--reuid=1000","--regid=1000","--clear-groups","--no-new-privs"};
    args.insert(args.end(),cmd.begin(),cmd.end());
    run(args);
}
static void install_frame_binary(Path binary,Path src,Path dest) {
    require(fs::canonical(binary)==fs::canonical(src)/binary.lexically_relative(src) && fs::is_regular_file(binary),
            "invalid Frame output "+binary.string());
    install(binary,dest,"0755");
}
static void build_valve_helpers(Path dir,Path out,Path root) {
    auto src=out/"steam-runtime-tools",dest=root/valve_dir.substr(1),vendor=out/"vendor";
    require(fs::create_directory(src),"existing helper workspace");
    auto archive=valve_helpers();
    verify(dir/archive.name,archive.sha);
    run({"tar","--no-same-owner","--strip-components=1","-xJf",dir/archive.name,"-C",src});
    run({"patch","-d",src,"--batch","--forward","--fuzz=0","-p1"},{},
         gaming/"pi5/steam/0001-build-selected-helpers.patch");
    verify(src/"meson.build","913ad5d87276a7c3960eb3ad4b0d5efa3bda3d1524cc206ac333763e06980af5");
    verify(src/"helpers/meson.build","10a61bda75d74daeabf8f77546963008b2fe1ef6aa32d5c68a7539bfa56e3d5f");
    auto notices=root/"usr/share/licenses/command-steam-runtime-tools";
    install(src/"COPYING",notices/"COPYING");
    install(src/"debian/copyright",notices/"copyright");
    for(auto& entry:fs::directory_iterator(src/"LICENSES"))
        install(entry.path(),notices/"LICENSES"/entry.path().filename());
    run({"chown","-Rh","1000:1000",src});
    frame_run(vendor,src,{"meson","setup","build","--prefix=/usr","--buildtype=release","--wrap-mode=nodownload",
              "-Dversion=0.20261208.0","-Dinstalled_tests=false","-Dgtk_doc=disabled","-Dintrospection=disabled",
              "-Dui=disabled","-Dman=disabled"});
    frame_run(vendor,src,{"ninja","-C","build","-j2","bin/steam-runtime-launch-client",
              "bin/"+valve_service,"helpers/aarch64-linux-gnu-exec"});
    auto exec=dest/valve_exec.substr(1);
    install_frame_binary(src/"build/bin/steam-runtime-launch-client",src,dest/"bin/steam-runtime-launch-client");
    install_frame_binary(src/"build/bin"/valve_service,src,exec/valve_service);
    install_frame_binary(src/"build/helpers/aarch64-linux-gnu-exec",src,exec/"aarch64-linux-gnu-exec");
    link_to(valve_link,dest/"bin/steam-runtime-launcher-service");
}
static void check_valve_helpers(Path root) {
    auto dest=root/valve_dir.substr(1);
    require(fs::read_symlink(dest/"bin/steam-runtime-launcher-service")==valve_link,"wrong launcher service");
    frame_run(root,dest,{"timeout","15","dbus-run-session","--","/tmp/source/bin/steam-runtime-launcher-service",
              "--alongside-steam","--","/tmp/source/bin/steam-runtime-launch-client","--alongside-steam",
              "--","/usr/bin/echo","ARM64_ALONGSIDE_OK"},false);
}
static void build_gamescope(Path dir,Path out,Path root) {
    auto src=out/"gamescope-src",dest=root/pi_scope.substr(1);
    require(fs::create_directory(src),"existing Gamescope workspace");
    for(const auto& s:gamescope_sources()) {
        auto archive=dir/s.archive.name,where=src/s.destination;
        verify(archive,s.archive.sha,s.archive.previous_sha);
        fs::create_directories(where);
        vector<string> tar={"tar","--no-same-owner","--strip-components=1","-xzf",archive,"-C",where};
        if(s.archive.name=="FidelityFX-SDK.tgz") {
            auto prefix="FidelityFX-SDK-"+s.archive.url.substr(s.archive.url.rfind('/')+1)+"/";
            for(auto file:{"LICENSE.txt","sdk/include/FidelityFX/gpu",
                    "sdk/src/backends/vk/shaders/frameinterpolation","sdk/src/backends/vk/shaders/opticalflow"})
                tar.push_back(prefix+file);
        }
        run(tar);
        install(where/s.license,root/"usr/share/licenses/command-gamescope"/Path(s.archive.name).stem()/s.license);
    }
    auto deps=src/"subprojects";
    for(auto lib:{"stb","glm"})
        fs::copy_file(deps/"packagefiles"/lib/"meson.build",deps/lib/"meson.build");
    for(auto patch:{"0001-keep-scanout-on-the-physical-seat.patch","0002-wayland-buffer.patch",
                    "0003-linear-modifier-fallback.patch"})
        run({"patch","-d",src,"--batch","--forward","--fuzz=0","-p1"},{},gaming/"pi5/gamescope"/patch);
    verify(src/"src/rendervulkan.cpp","6219989f6567a2712eb9a082373ca8d8b12ae11d97e885ee297619d417489402");
    verify(src/"src/Backends/WaylandBackend.cpp","530a8f3c5177b635ba608f6a46d556d16aafe1b6be534a9647baca71854c6926");
    verify(src/"src/Backends/WaylandFrame.h","d966bbe17f98f21250e20e10ebc2f8fb7858013a4bd53e484bf8202c2cd53a61");
    auto scripts=src/"scripts/00-gamescope";
    for(auto& entry:fs::recursive_directory_iterator(scripts))
        if(fs::is_regular_file(entry.symlink_status()) && entry.path().extension()==".lua")
            install(entry.path(),dest/entry.path().lexically_relative(src));
    run({"chown","-Rh","1000:1000",src});
    auto compile=[&](vector<string> cmd) { frame_run(out/"vendor",src,cmd); };
    compile({"meson","setup","build","--prefix=/usr","--buildtype=release","--wrap-mode=nodownload",
             "-Dbenchmark=disabled","-Denable_gamescope_wsi_layer=false","-Denable_openvr_support=false",
             "-Denable_tests=false","-Dpipewire=disabled"});
    compile({"ninja","-C","build","-j2","src/gamescope"});
    compile({"./build/src/gamescope","--help"});
    install_frame_binary(src/"build/src/gamescope",src,dest/"gamescope");
}
// The new compositor has two extra patches. Keep the exact scripts and
// launcher helpers of the original bundle without altering its manifest.
static void check_scope_files(Path dest,Path out) {
    auto legacy=gaming/"pi5/steam/payload.sha";
    verify(legacy,"c7b414078189bcdcbc142ea0a327e5542cd18a36b2ef0748aaaac02ca5a22bdc");
    auto manifest=read_text(legacy);
    require(manifest.substr(64).starts_with("  gamescope\n"),"unexpected first manifest entry");
    manifest.replace(0,64,"fdddc14053688797a17a84edcae8dd0ddb5bfcc9412f9b21a103ffafe1d6e725");
    istringstream entries(manifest);
    for(string hash,file;entries>>hash>>file;) verify(dest/file,hash);
    write_text(out/"gamescope.sha256",manifest);
}
static void check_gamescope(Path root,Path out) {
    require(read_text(root/"usr/local/lib/command-os/switch.env")==pi_switch_settings(),"wrong Gaming Mode settings");
    verify(root/"usr/bin/gamescope","b04704f0b5724165134ea28db611bbf704e4217ca53f9d95778687a20be6ff41");
    check_scope_files(root/pi_scope.substr(1),out);
    run({"chroot",root,"/usr/lib/ld-linux-aarch64.so.1","--list",pi_scope+"/gamescope"});
    check_valve_helpers(root);
}
