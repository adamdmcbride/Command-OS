// Test-only PID 1. Phase one builds the production initramfs in a disposable
// overlay on the pinned, read-only SteamOS disk. Phase two confirms the
// firmware entry reached the expected NVMe root without a loader override.
#define main builder_main
#include "main.cpp"
#undef main
#include <sys/reboot.h>
#include <sys/syscall.h>

static void must(bool ok,const char* step) {
    if(!ok) throw runtime_error(string(step)+" errno="+to_string(errno));
}
static void attach(const char *from,const char *to,const char *type,unsigned long flags=0,const char *opts=nullptr) {
    fs::create_directories(to);
    must(!mount(from,to,type,flags,opts),to);
}
static void user_save(const Path& save,bool seed) {
    const auto child=fork();
    must(child>=0,"fork test user");
    if(!child) {
        if(setgroups(0,nullptr)||setgid(1000)||setuid(1000)) _exit(1);
        if(seed) {
            char bytes[4096];
            if(!ifstream("/dev/urandom",ios::binary).read(bytes,sizeof bytes)) _exit(2);
            int fd=open(save.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
            if(fd<0 || write(fd,bytes,sizeof bytes)!=sizeof bytes || fsync(fd) || close(fd)) _exit(3);
        }
        struct stat st{};
        if(lstat(save.c_str(),&st) || !S_ISREG(st.st_mode) || st.st_uid!=1000 ||
           st.st_size!=4096 || access(save.c_str(),R_OK|W_OK)) _exit(4);
        _exit(0);
    }
    int status=0;
    must(waitpid(child,&status,0)==child && status==0,"save access");
}
static void boot_test() {
    const auto args=read_text("/proc/cmdline");
    require(args.find("command.desktop=1")!=string::npos &&
            args.find("root=UUID="+read_text("/expected-uuid"))!=string::npos,"unexpected boot arguments");
    const bool trial=args.find("command.test=reject")!=string::npos;
    require(trial==fs::exists("/trial-only"),"wrong system generation");
    bool full=args.find("command.test.full=1")!=string::npos;
    if(full) {
        vendor_release("/",false);
        require(getpid()==1 && args.find("init=/intel-check")!=string::npos,"wrong test init");
        for(auto file:{"/usr/bin/kwin_wayland","/usr/bin/plasmashell","/usr/bin/gamescope",
                       "/usr/bin/steam-jupiter","/usr/local/bin/command-os-session",
                       "/usr/bin/command-omarchy-session","/var/lib/command-os/omarchy/omarchy-root.sfs"})
            require(fs::is_regular_file(file),string("missing ")+file);
    }
    struct stat root{},disk{};
    must(!stat("/",&root) && !stat(trial?"/dev/vda":"/dev/nvme0n1p2",&disk) &&
         S_ISBLK(disk.st_mode) && root.st_dev==disk.st_rdev,"root device");
    string serial;
    getline(ifstream("/sys/block/vdb/serial"),serial);
    require(serial=="COMMANDTESTHOME","wrong home disk");
    attach("/dev/vdb","/home","ext4",MS_NODEV|MS_NOSUID|MS_NOEXEC);
    const Path save="/home/deck/Games/save.bin", recent="/home/deck/Games/recent.bin";
    const bool seed=!trial && !fs::exists("/boot-ok");
    if(seed) {
        fs::create_directories(save.parent_path());
        must(!chown(save.parent_path().c_str(),1000,1000),"save directory");
    }
    user_save(save,seed);
    if(!seed) user_save(recent,trial);
    if(full) {
        Path marker=trial?"/home/rejected":seed?"/home/baseline":"/home/restored";
        require(!fs::exists(marker),"duplicate boot phase");
        write_text(marker,args);
    }
    must(!umount("/home"),"detach home");
    require(!fs::exists("/trial-rejected") && !fs::exists("/restore-ok"),"wrong recovery order");
    write_text(trial?"/trial-rejected":seed?"/boot-ok":"/restore-ok",args);
    cout<<(trial?"COMMAND_INTEL_TRIAL_REJECTED":"COMMAND_INTEL_NVME_OK")<<endl;
}
static void build_test() {
    require(read_text("/proc/cmdline").find("command.test=intel-build")!=string::npos,"wrong VM");
    string serial;
    getline(ifstream("/sys/block/vdb/serial"),serial);
    require(serial=="COMMANDTESTBOOT" && read_text("/sys/block/vda/ro")=="1\n","wrong disks");
    attach("/dev/vda","/vendor","btrfs",MS_RDONLY|MS_NODEV|MS_NOSUID,"rescue=nologreplay,subvolid=5");
    int fd=open("/overlay.ko",O_RDONLY|O_CLOEXEC);
    must(fd>=0 && !syscall(SYS_finit_module,fd,"",0),"load overlay");
    close(fd);
    attach("tmpfs","/scratch","tmpfs",MS_NOSUID|MS_NODEV,"size=1400m");
    fs::create_directory("/scratch/upper");
    fs::create_directory("/scratch/work");
    attach("overlay","/os","overlay",0,"lowerdir=/vendor,upperdir=/scratch/upper,workdir=/scratch/work");
    attach("/dev/vdb","/os/result","ext4",MS_NODEV|MS_NOSUID|MS_NOEXEC);
    attach("/os","/os/target",nullptr,MS_BIND);
    for(string p:{"dev","proc","sys"}) attach(("/"+p).c_str(),("/os/"+p).c_str(),nullptr,MS_BIND);
    must(!chroot("/os") && !chdir("/"),"chroot");
    setenv("PATH","/usr/bin",1);
    setenv("LC_ALL","C",1);
    cout<<"COMMAND_INTEL_BUILD_BEGIN"<<endl;
    initramfs("/target","/result");
    fs::copy_file("/boot/command-initramfs.img","/result/command-initramfs.img");
    must(!umount("/result"),"detach result");
    cout<<"COMMAND_INTEL_INITRAMFS_OK"<<endl;
}
int main() {
    if(getpid()!=1 || getuid()!=0 || !fs::is_regular_file("/intel-fixture")) return 64;
    try {
        if(!fs::exists("/proc/cmdline")) attach("proc","/proc","proc");
        if(!fs::exists("/dev/null")) attach("devtmpfs","/dev","devtmpfs");
        if(!fs::exists("/sys/block")) attach("sysfs","/sys","sysfs");
        if(fs::exists("/expected-uuid")) boot_test();
        else build_test();
    } catch(const exception& e) { cerr<<"COMMAND_INTEL_TEST_FAILED "<<e.what()<<endl; }
    sync();
    reboot(RB_POWER_OFF);
    return 1;
}
