#pragma once
#include <istream>
#include <stdexcept>
#include <string>
#include <vector>

namespace intel {
// Check the ELF identification and machine before relying on an ABI directory.
// Desktop preflight must not dlopen drivers into the controller.
inline bool driver_abi(std::istream& input,bool amd64) {
    char h[20]{};
    return input.read(h,sizeof h) && std::string(h,4)=="\x7f" "ELF" &&
        h[4]==(amd64?2:1) && h[5]==1 && h[6]==1 && // class, little-endian, current
        h[16]==3 && h[17]==0 && // ET_DYN
        h[18]==(amd64?62:3) && h[19]==0; // EM_X86_64 or EM_386
}
// Reconstruct only the managed desktop layout. The capsule has its own
// library search path, which must never be forwarded wholesale to the host.
template<class Available>
std::vector<std::string> desktop_graphics(std::string current, std::string legacy,
                                         std::string bridge, Available installed) {
    using namespace std;
    const string start="/opt/command-os/desktop-mesa", end="/hasvk.json";
    const string stock="/opt/command-os/graphics/";
    const bool direct=current.starts_with(start) || legacy.starts_with(start);
    if (!direct && bridge.empty()) return {};
    // Command Modes calls back through command-omarchy-session --run. That
    // capsule re-applies the original graphics/env.sh before the controller.
    if (direct && (current!=legacy || (!bridge.empty() && bridge!=current)))
        throw runtime_error("conflicting Intel desktop drivers");
    if (!direct) {
        auto original=[&](const string& value) {
            auto icd=stock+"share/vulkan/icd.d/";
            return value.empty() || value==icd+"intel_hasvk_icd.json" ||
                   value==icd+"intel_hasvk_icd.json:"+icd+"lvp_icd.json";
        };
        if (!original(current) || !original(legacy))
            throw runtime_error("unexpected Intel capsule driver override");
        current=bridge;
    }
    if (!current.starts_with(start) || !current.ends_with(end) ||
        current.size()<=start.size()+end.size() || current.size()>160)
        throw runtime_error("invalid Intel desktop driver path");
    const auto base=current.substr(0,current.size()-end.size());
    if (base.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-.",start.size())!=string::npos)
        throw runtime_error("invalid Intel desktop package name");
    for (auto file:{"/hasvk.json","/egl.json"})
        if (!installed(base+file)) throw runtime_error("incomplete Intel desktop package: "+base+file);
    const auto a=base+"/lib64", b=base+"/lib32";
    // Xwayland also needs the OpenGL and buffer paths independently of HasVK.
    for(const auto& dir:{a,b})
        for(auto file:{"/libvulkan_intel_hasvk.so","/libEGL_mesa.so.0","/libGLX_mesa.so.0",
                       "/libgbm.so.1","/gbm/dri_gbm.so","/dri/crocus_dri.so"})
            if(!installed(dir+file))throw runtime_error("missing or incompatible Intel driver: "+dir+file);
    return {"--setenv=LD_LIBRARY_PATH="+a+":"+b+":"+stock+"lib:"+stock+"lib32",
            "--setenv=LIBGL_DRIVERS_PATH="+a+"/dri:"+b+"/dri",
            "--setenv=GBM_BACKENDS_PATH="+a+"/gbm:"+b+"/gbm",
            "--setenv=__EGL_VENDOR_LIBRARY_FILENAMES="+base+"/egl.json",
            "--setenv=__GLX_VENDOR_LIBRARY_NAME=mesa",
            "--setenv=VK_DRIVER_FILES="+current,
            "--setenv=VK_ICD_FILENAMES="+current};
}

// command-seat can also run KWin. Accept the original Omarchy entry point
// and the managed Mesa variant only, including its exact Hyprland arguments.
inline bool omarchy_seat(const std::string& exec) {
    using namespace std;
    const string head="argv[]=/usr/bin/dbus-run-session -- /usr/bin/command-omarchy-session";
    auto begin=exec.find(head);
    if(begin==string::npos) return false;
    auto end=exec.find(" ;",begin);
    if(end==string::npos || exec.find("argv[]=",end)!=string::npos) return false;
    auto args=exec.substr(begin,end-begin);
    if(args==head) return true;
    const string prefix=head+" --run /usr/bin/env ";
    const string key=" VK_DRIVER_FILES=";
    auto start=args.find(key);
    if(!args.starts_with(prefix) || start==string::npos) return false;
    start+=key.size();
    auto path=args.substr(start,args.find(' ',start)-start);
    if(path.empty())return false;
    string expected=prefix;
    try {
        auto flags=desktop_graphics(path,path,"",[](const string&){return true;});
        if(flags.empty())return false;
        for(auto& flag:flags)expected+=flag.substr(sizeof("--setenv=")-1)+" ";
    } catch(const runtime_error&){return false;}
    return args==expected+"/usr/bin/start-hyprland -- --config /mnt/command-omarchy/omarchy-session.lua";
}
}
