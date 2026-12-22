#include "desktop-graphics.hpp"
#include <iostream>
#include <set>
#include <sstream>
using namespace std;

int main() try {
    const string base="/opt/command-os/desktop-mesa27-joint-v", icd=base+"/hasvk.json";
    const string stock="/opt/command-os/graphics/share/vulkan/icd.d/";
    const auto original=stock+"intel_hasvk_icd.json:"+stock+"lvp_icd.json";
    set<string> files={icd,base+"/egl.json"};
    for(bool wide:{true,false}) {
        string dir=base+(wide?"/lib64/":"/lib32/");
        for(auto name:{"libvulkan_intel_hasvk.so","libEGL_mesa.so.0","libGLX_mesa.so.0",
                       "libgbm.so.1","gbm/dri_gbm.so","dri/crocus_dri.so"})
            files.insert(dir+name);
        string elf(20,'\0');
        elf.replace(0,4,"\177ELF");
        elf[4]=wide?2:1;
        elf[5]=elf[6]=1;
        elf[16]=3;
        elf[18]=wide?62:3;
        auto valid=[](string bytes,bool amd64) {
            istringstream input(bytes);
            return intel::driver_abi(input,amd64);
        };
        if(!valid(elf,wide) || valid(elf,!wide) || valid(elf.substr(0,19),wide))
            throw runtime_error("incorrect Intel ABI selection");
        for(auto index:{0,4,5,6,16,17,18,19}) {
            auto bad=elf;
            bad[index]^=1;
            if(valid(bad,wide))throw runtime_error("invalid driver header accepted");
        }
    }
    auto present=files;
    auto select=[&](string current,string legacy,string bridge=""){
        return intel::desktop_graphics(current,legacy,bridge,[&](const string& file){
            return present.contains(file);
        });
    };
    auto reject=[&](string current,string legacy,string bridge=""){
        try { select(current,legacy,bridge); } catch(const runtime_error&) { return; }
        throw runtime_error("accepted ambiguous desktop provider");
    };
    if(!select(original,original).empty() || !select("","").empty())
        throw runtime_error("changed generic selection");
    const vector<string> expected={
        "--setenv=LD_LIBRARY_PATH="+base+"/lib64:"+base+"/lib32:/opt/command-os/graphics/lib:/opt/command-os/graphics/lib32",
        "--setenv=LIBGL_DRIVERS_PATH="+base+"/lib64/dri:"+base+"/lib32/dri",
        "--setenv=GBM_BACKENDS_PATH="+base+"/lib64/gbm:"+base+"/lib32/gbm",
        "--setenv=__EGL_VENDOR_LIBRARY_FILENAMES="+base+"/egl.json",
        "--setenv=__GLX_VENDOR_LIBRARY_NAME=mesa",
        "--setenv=VK_DRIVER_FILES="+icd,"--setenv=VK_ICD_FILENAMES="+icd};
    if(select(icd,icd)!=expected || select(original,original,icd)!=expected ||
       select(icd,icd,icd)!=expected)
        throw runtime_error("desktop selection did not survive callback");
    const string head="{ path=/usr/bin/dbus-run-session ; argv[]=/usr/bin/dbus-run-session -- /usr/bin/command-omarchy-session";
    string launch=head+" --run /usr/bin/env ";
    for(auto& row:expected)launch+=row.substr(9)+" ";
    auto hypr=launch+"/usr/bin/start-hyprland -- --config /mnt/command-omarchy/omarchy-session.lua";
    if(!intel::omarchy_seat(head+" ; }") || !intel::omarchy_seat(hypr+" ; }") ||
        intel::omarchy_seat(launch+"/usr/bin/kwin_wayland ; }") ||
        intel::omarchy_seat(hypr+" extra ; }") || intel::omarchy_seat(head+" --run /bin/true ; }"))
        throw runtime_error("incorrect Intel seat detection");
    reject(icd,original);
    reject(original,icd);
    reject(icd,icd,"/tmp/hasvk.json");
    reject("/tmp/hasvk.json",original,icd);
    reject(original,original,"/tmp/hasvk.json");
    for(auto value:{base+"/../other/hasvk.json",icd+":"+icd,base+"/other.json",base+" /hasvk.json"})
        reject(value,value);
    for(const auto& file:files){
        present.erase(file);
        reject(icd,icd);
        reject(original,original,icd);
        present.insert(file);
    }
    cout<<"Intel desktop provider and callback checks passed\n";
    return 0;
} catch(const exception& e) {cerr<<e.what()<<'\n';return 1;}
