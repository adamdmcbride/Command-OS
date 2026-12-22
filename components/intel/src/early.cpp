// Command OS x86_64 bootstrap. The VM defaults to vda2. Physical images
// explicitly opt into UUID discovery in the initramfs at build time.
// If the initramfs carries /command-run, its contents are published into the new root's /run
// before systemd starts (units, drop-ins, tools; components/intel/macbookpro11/run). Nothing is
// written to the root disk, and taking the boot file away takes them away.
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <array>
#include <dirent.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
[[noreturn]] void fail(const char* step) {
    dprintf(2,"COMMAND FAIL early %s: %s\n",step,strerror(errno));
    sync();
    for (;;) pause();
}
void fs(const char* type,const char* path){
    if(mount(type,path,type,0,nullptr)<0) fail(path);
}
bool matches(int fd, const std::string& wanted){
    std::array<uint8_t,120> sb{};
    if(pread(fd,sb.data(),sb.size(),1024)!=ssize_t(sb.size()) || sb[56]!=0x53 || sb[57]!=0xef) return false;
    std::string id;
    for(unsigned i=0;i<16;i++){
        if(i==4||i==6||i==8||i==10) id+='-';
        char bytes[3];snprintf(bytes,sizeof bytes,"%02x",sb[104+i]);id+=bytes;
    }
    return id==wanted;
}
std::string findRoot(const std::string& id){
    DIR* devices=opendir("/sys/class/block");
    if(!devices)fail("sysfs block list");
    std::string result;
    while(auto* entry=readdir(devices)){
        std::string name=entry->d_name;
        if(access(("/sys/class/block/"+name+"/partition").c_str(),F_OK))continue;
        std::string path="/dev/"+name;
        int fd=open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
        if(fd<0)continue;
        bool found=matches(fd,id);
        close(fd);
        if(!found)continue;
        if(!result.empty()){errno=EEXIST;fail("duplicate root UUID");}
        result=path;
    }
    closedir(devices);
    return result;
}
bool mountpoint(const char* path,const char* parent){
    struct stat a{},b{};
    return !stat(path,&a)&&!stat(parent,&b)&&a.st_dev!=b.st_dev;
}
// Keep the MacBook's existing cooling payload independent of optional desktop files.
// Both services must use the same tmpfs. Never write them to the root filesystem.
bool runtimeCooling(){
    namespace fs=std::filesystem;
    constexpr auto root="/newroot/run";
    struct stat st{};
    if(lstat(root,&st)||!S_ISDIR(st.st_mode))return false;
    if(!mountpoint(root,"/newroot")&&
       mount("tmpfs",root,"tmpfs",MS_NOSUID|MS_NODEV,"mode=0755,size=20%"))return false;
    const auto units=fs::path(root)/"systemd/system";
    const auto wants=units/"multi-user.target.wants";
    std::error_code ec;
    fs::create_directories(wants,ec);
    if(ec)return false;
    auto publish=[&](const char* source,const fs::path& dest,mode_t mode){
        struct stat file{};
        return !lstat(source,&file)&&S_ISREG(file.st_mode)&&file.st_size>0&&
               fs::copy_file(source,dest,fs::copy_options::none,ec)&&!chmod(dest.c_str(),mode);
    };
    return publish("/command-cooling","/newroot/run/command-cooling",0755)&&
           publish("/command-cooling.service",units/"command-cooling.service",0644)&&
           !symlink("../command-cooling.service",(wants/"command-cooling.service").c_str());
}
// Optional: a failure is logged and the boot goes on without the extras.
void publishRun(){
    namespace fs=std::filesystem;
    if(access("/command-run",F_OK))return;
    // Another step may already have given /run a tmpfs (in the initramfs, moved over later, or on
    // the new root). Use that one; never stack a second tmpfs over it.
    const char* target="/newroot/run";
    if(mountpoint("/run","/"))target="/run";
    else if(!mountpoint("/newroot/run","/newroot")&&
            mount("tmpfs","/newroot/run","tmpfs",MS_NOSUID|MS_NODEV,"mode=0755")){
        dprintf(2,"COMMAND early: /run tmpfs failed: %s; boot without /command-run\n",strerror(errno));
        return;
    }
    std::error_code ec;
    fs::copy("/command-run",target,fs::copy_options::recursive|fs::copy_options::copy_symlinks|
             fs::copy_options::overwrite_existing,ec);
    if(ec){
        dprintf(2,"COMMAND early: publishing /command-run failed: %s\n",ec.message().c_str());
        return;
    }
    unsigned n=0;
    for(auto it=fs::recursive_directory_iterator("/command-run",ec);!ec&&it!=fs::recursive_directory_iterator();it.increment(ec))++n;
    if(ec)dprintf(2,"COMMAND early: counting /command-run failed: %s\n",ec.message().c_str());
    else dprintf(2,"COMMAND published %u entries from /command-run to %s\n",n,target);
}
// Carry an existing initramfs /run (including cooling state) across switch_root.
// Do not cover another mount prepared on the destination.
bool moveRun(){
    if(!mountpoint("/run","/"))return true;
    if(mountpoint("/newroot/run","/newroot")){errno=EBUSY;return false;}
    return mount("/run","/newroot/run",nullptr,MS_MOVE,nullptr)==0;
}
int main(){
    if(getpid()!=1) return 64;
    fs("devtmpfs","/dev");fs("proc","/proc");fs("sysfs","/sys");
    dprintf(2,"COMMAND early x86_64\n");
    if(access("/sys/firmware/efi",F_OK)) fail("UEFI");
    std::ifstream list("/module-order");
    std::string module;
    while(list>>module){
        int f=open(module.c_str(),O_RDONLY|O_CLOEXEC);
        if(f<0 || (syscall(SYS_finit_module,f,"",0)<0 && errno!=EEXIST))fail(module.c_str());
        close(f);
    }
    std::string id;
    std::ifstream("/root-uuid")>>id;
    if(id.size()!=36)fail("UUID");
    const bool native=access("/discover-root",F_OK)==0;
    std::string path;
    for(unsigned i=0;i<300 && path.empty();i++){
        if(native)path=findRoot(id);
        else if(!access("/dev/vda2",F_OK))path="/dev/vda2";
        if(path.empty())usleep(100000);
    }
    if(path.empty()){errno=ENODEV;fail("root not found");}
    int disk=open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(disk<0 || !matches(disk,id))fail("root UUID mismatch");
    struct stat block{}, mounted{};
    if(fstat(disk,&block)||!S_ISBLK(block.st_mode))fail("not a block device");
    if(stat(path.c_str(),&mounted)||mounted.st_rdev!=block.st_rdev)fail("root changed");
    if(mount(path.c_str(),"/newroot","ext4",0,nullptr))fail("root mount");
    if(stat("/newroot",&mounted)||mounted.st_dev!=block.st_rdev)fail("wrong mount");
    close(disk);
    if(access("/newroot/etc/command-intel-release",R_OK))fail("release marker");
    dprintf(2,"COMMAND matched %s root %s on %s\n",native?"native":"VM",id.c_str(),path.c_str());
    if(moveRun()){
        if(!access("/command-cooling",F_OK))
            dprintf(2,"COMMAND cooling runtime %s\n",runtimeCooling()?"ready":"unavailable");
        publishRun();
    }else dprintf(2,"COMMAND early: cannot transfer /run: %s; boot without /command-run\n",strerror(errno));
    for(auto p:{"/dev","/proc","/sys"}){
        auto target=std::string("/newroot")+p;
        if(mount(p,target.c_str(),nullptr,MS_MOVE,nullptr))fail(p);
    }
    if(chdir("/newroot")||mount(".","/",nullptr,MS_MOVE,nullptr)||chroot(".")||chdir("/"))fail("switch root");
    execl("/usr/lib/systemd/systemd","systemd",nullptr);fail("systemd");
}
