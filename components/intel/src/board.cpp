// Read-only Linux display, power and input inventory. No clocks or modes are set.
#include <filesystem>
#include <sstream>
#include <fstream>
#include <iostream>
#include <string>
#include <cstdlib>
#include <unistd.h>
#include <sys/utsname.h>
using namespace std;
namespace fs=std::filesystem;
string first(const fs::path& file) {
    string line;
    if(!getline(ifstream(file),line))return "";
    return line;
}
void show(const fs::path& base,initializer_list<string> keys) {
    for(const auto& k:keys) {
        auto v=first(base/k);
        if(!v.empty())cout<<base.filename().string()<<"/"<<k<<"="<<v<<"\n";
    }
}
int main() {
    utsname u{};
    if(uname(&u))return 2;
    cout<<u.machine<<" "<<u.release<<"\n";
    show("/sys/class/dmi/id",{"sys_vendor","product_name","board_name"});
    show("/sys/kernel/sched_ext",{"state"});
    show("/sys/devices/system/cpu/cpufreq/policy0",{"scaling_driver","scaling_governor","scaling_cur_freq"});
    show("/sys/block/zram0",{"comp_algorithm","disksize"});
    for(const char* group:{"drm","backlight","power_supply","thermal","hwmon","input"}) {
        error_code ec;
        for(const auto& dir:fs::directory_iterator(fs::path("/sys/class")/group,ec)) {
            auto p=dir.path();
            string name=p.filename();
            if(name.starts_with("card")){
                show(p,{"status","enabled","modes","device/vendor","device/device","device/power/runtime_status",
                     "gt/gt0/rps_cur_freq_mhz","gt/gt0/rps_act_freq_mhz","gt/gt0/rps_min_freq_mhz","gt/gt0/rps_max_freq_mhz"});
                auto driver=fs::read_symlink(p/"device/driver",ec);
                if(!ec)cout<<name<<" driver="<<driver.filename().string()<<"\n";
            } else if(name.starts_with("thermal_zone"))show(p,{"type","temp"});
            else if(name.starts_with("hwmon"))show(p,{"name","fan1_input","temp1_input"});
            else if(name.starts_with("input"))show(p,{"name"});
            else if(string(group)=="backlight") show(p,{"brightness","actual_brightness","max_brightness"});
            else if(string(group)=="power_supply") show(p,{"online","status","capacity"});
        }
    }
    cout<<"COMMAND BOARD INVENTORY COMPLETE\n";
}
