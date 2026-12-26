// Compile the full board kernel from the pinned upstream Git tree.
// Run unprivileged on a native Linux builder at the Command OS checkout root.
#include "replay.hpp"
#include <algorithm>
#include <sstream>
#include <thread>
using namespace replay;

static void write(const path& file,const string& text) {
    std::ofstream stream;
    stream.exceptions(std::ios::badbit|std::ios::failbit);
    stream.open(file);
    stream<<text;
    stream.close();
}

static void replace(string& text,const string& from,const string& to) {
    auto p=text.find(from);
    require(p!=string::npos && text.find(from,p+1)==string::npos,"unexpected source: "+from);
    text.replace(p,from.size(),to);
}

int main(int argc,char** argv) try {
    require(argc==3,"usage: command-kernel intel|pi5 NEW-OUTPUT");
    const string target=argv[1];
    const bool pi=target=="pi5";
    require(pi||target=="intel","invalid board");
    const auto out=workspace(argv[2]),git=out/"linux.git",src=out/"linux",pkg=out/"package";
    const auto repo=fs::current_path(), k=repo/"components/pi5/kernel";
    const auto board=k/"board/r28",intel=repo/"components/intel/macbookpro11/kernel";
    const string revision=pi?"292ac9b693fa0ccb541abb54c60a8507507ce364":"0c2bc7e77f8a46125d6da37a048612fe7dd4be24";
    const string expected=pi?"66f77a139d5587ee345f7a75128764a9c45b3350":"28613769879e3e464ed3ad3db8c8f406bfe030ad";
    run({"git","init","--bare","-q","--object-format=sha1",git});
    run({"git","-c","credential.helper=","fetch","--no-tags","--depth=1",
         "https://github.com/torvalds/linux.git",revision},git);
    require(run({"git","rev-parse","FETCH_HEAD"},git)==revision+"\n","wrong upstream commit");
    run({"git","read-tree",revision},git);
    auto apply=[&](const path& file) {
        run({"git","apply","--cached","--whitespace=nowarn",file},git);
    };
    if(pi) {
        apply(k/"board/r26/command-r26.patch");
        auto v3d=k/"v3d/patches";
        std::istringstream list(read_text(v3d/"series"));
        for(string name;std::getline(list,name);)apply(local_file(v3d,name));
        apply(k/"v3d/0001-v3d-syncobj-timeline.patch");
        apply(repo/"components/mesa/pi5/hw/kernel/0003-v3d-userptr-r28.patch");
        apply(board/"board-io/board.patch");
        apply(board/"board-io/combined/joint.patch");
        for(auto f:{"rtc-d0.patch","axi.patch","pmic.patch"})apply(board/"source"/f);
    } else {
        for(string rev:{"hsw13","hsw14"})apply(intel/rev/(rev+".patch"));
    }
    require(run({"git","write-tree"},git)==expected+"\n","wrong complete Linux tree");
    std::cout<<"Verified complete patched kernel tree "<<expected<<std::endl;
    fs::create_directory(src);
    run({"git","--git-dir="+git.string(),"--work-tree="+src.string(),"checkout-index","--all"},src);
    if(pi) {
        // Keep the original replay immutable. Build the same ABI in C.
        auto file=src/"lib/Kconfig";
        string config=read_text(file);
        replace(config,"depends on ARM64 && ARCH_BCM2835 && ARM64_4K_PAGES && RUST",
                       "depends on ARM64 && ARCH_BCM2835 && ARM64_4K_PAGES");
        replace(config,"Private experiment for the Command r28 Pi kernel. Keep disabled\n"
                       "\t  for the distribution kernel. Requires built-in Rust helpers.",
                       "Use the built-in Command board helpers on Raspberry Pi 5.");
        write(file,config);
        fs::copy_file(repo/"builder/drivers/command_io.c",src/"lib/command_io.c");
    }
    const auto base=pi?k/"board/r26/r26.config":intel/"hsw13/hsw13.config";
    verify(base,pi?"1fd1dd6c5c653905e138da63a0c83fd467971e4946bfe3c14940f0d05dcbdc38":
                   "fa550c8828b5b09b3b238f3a822c98cc46751f517ed208965fb21b65d973b9c9");
    fs::copy_file(base,src/".config");
    const string suffix=pi?"-command-pi5-r28-public":"-command-hsw14-public";
    const string release=(pi?"7.4.0-rc6":"7.4.0-rc7")+suffix;
    vector<string> config={"scripts/config","--set-str","LOCALVERSION",suffix,"--disable","LOCALVERSION_AUTO",
        "--disable","RUST","--disable","WERROR","--disable","DEBUG_INFO_DWARF5","--enable","DEBUG_INFO_NONE",
        "--disable","DEBUG_INFO_BTF","--set-str","INITRAMFS_SOURCE","","--set-str","SYSTEM_TRUSTED_KEYS",""};
    if(pi)config.insert(config.end(),{"--enable","COMMAND_PI_IO","--enable","DRM_VC4_HDMI_CEC",
        "--module","RPI_AXI_PMU","--module","SENSORS_RASPBERRYPI_PMIC",
        "--disable","DRM_CLIENT_DEFAULT_VRCONSOLE","--enable","DRM_CLIENT_DEFAULT_FBDEV"});
    else config.insert(config.end(),{"--enable","NETFILTER_ADVANCED","--enable","NF_TABLES_INET",
        "--module","BT_RFCOMM","--enable","BT_RFCOMM_TTY","--enable","CFS_BANDWIDTH","--enable","UCLAMP_TASK_GROUP",
        "--enable","LEDS_CLASS_MULTICOLOR","--module","HID_PLAYSTATION","--module","HID_NINTENDO","--module","NTSYNC"});
    run(config,src);
    auto make=[&](vector<string> targets) {
        vector<string> args={"make","-s","-j"+std::to_string(std::min(4u,std::max(1u,std::thread::hardware_concurrency()))),
            pi?"ARCH=arm64":"ARCH=x86_64","KBUILD_BUILD_USER=command","KBUILD_BUILD_HOST=builder",
            "KBUILD_BUILD_VERSION=1","LOCALVERSION="};
        if(pi)args.push_back("KCFLAGS=-mtune=cortex-a76");
        args.insert(args.end(),targets.begin(),targets.end());
        std::cout<<run(args,src)<<std::flush;
    };
    make({"olddefconfig"});
    auto resolved=read_text(src/".config");
    auto check=[&](string key) {
        require(resolved.find("\nCONFIG_"+key+"\n")!=string::npos,"missing CONFIG_"+key);
    };
    for(auto key:{"EXT4_FS=y","BTRFS_FS=y","SQUASHFS=y","INPUT_UINPUT=y","HID_STEAM=y","BLK_DEV_NVME=y",
                  "HID_NINTENDO=m","MODULES=y","IKCONFIG=y","INITRAMFS_SOURCE=\"\""})check(key);
    if(pi) {
        for(auto key:{"COMMAND_PI_IO=y","DRM_V3D=y","DRM_VC4=y","DRM_VC4_HDMI_CEC=y","ARM64_4K_PAGES=y",
                      "RPI_AXI_PMU=m","SENSORS_RASPBERRYPI_PMIC=m","BRCMFMAC=m","HID_PLAYSTATION=y",
                      "NTSYNC=y","MMC_SDHCI_BRCMSTB=y","PINCTRL_RP1=y"})check(key);
    } else {
        for(auto key:{"DRM_I915=y","SENSORS_APPLESMC=y","SND_HDA_INTEL=y","HID_APPLE=y","EFI_STUB=y",
                      "NTSYNC=m","HID_PLAYSTATION=m","BT_RFCOMM=m","NF_TABLES_INET=y","CFS_BANDWIDTH=y"})check(key);
    }
    fs::create_directory(pkg);
    fs::copy_file(src/".config",pkg/"config");
    std::cout<<"Resolved public configuration for "<<release<<std::endl;
    if(pi)make({"Image.gz","broadcom/bcm2712-d-rpi-5-b.dtb","broadcom/bcm2712-rpi-5-b.dtb","modules"});
    else make({"bzImage","modules"});
    require(read_text(src/"include/config/kernel.release")==release+"\n","wrong kernel release");
    make({"modules_install","INSTALL_MOD_PATH="+pkg.string(),"INSTALL_MOD_STRIP=1"});
    auto mods=pkg/"lib/modules"/release;
    for(auto name:{"build","source"})if(fs::is_symlink(mods/name))fs::remove(mods/name);
    run({"depmod","-b",pkg,release});
    require(fs::is_regular_file(mods/"modules.dep.bin"),"missing module index");
    fs::copy_file(src/(pi?"arch/arm64/boot/Image.gz":"arch/x86/boot/bzImage"),pkg/"linux");
    if(pi)for(auto name:{"bcm2712-d-rpi-5-b.dtb","bcm2712-rpi-5-b.dtb"})
        fs::copy_file(src/"arch/arm64/boot/dts/broadcom"/name,pkg/name);
    write(pkg/"source",revision+"\n"+expected+"\n");
    write(pkg/"release",release+"\n");
    vector<string> inventory={"sha256sum"};
    for(auto& f:fs::recursive_directory_iterator(pkg)) {
        auto status=f.symlink_status();
        if(fs::is_directory(status))continue;
        require(fs::is_regular_file(status),"unexpected kernel package link");
        inventory.push_back(f.path().lexically_relative(pkg).string());
    }
    std::sort(inventory.begin()+1,inventory.end());
    write(pkg/"SHA256SUMS",run(inventory,pkg));
    std::cout<<run({"sha256sum","linux","config","source","release"},pkg);
    finish(out,release);
    return 0;
} catch(const std::exception& error) {
    std::cerr<<"command-kernel: "<<error.what()<<'\n';
    return 1;
}
