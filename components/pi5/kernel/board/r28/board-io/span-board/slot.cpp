// SPDX-License-Identifier: GPL-2.0
// Single-phase boardup3 installer. The operator owns mounts, recovery and boot.
#include <sys/file.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/loop.h>
#include <unistd.h>
#include <fcntl.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
namespace fs = std::filesystem;
using std::string;
extern "C" int EVP_Q_digest(void*, const char*, const char*, const void*, size_t,
                            unsigned char*, size_t*);
static void check(bool ok, const string &why) {
    if (!ok) throw std::runtime_error(why);
}
struct FD {
    int fd;
    explicit FD(int n) : fd(n) { check(n >= 0, "open"); }
    FD(const FD&) = delete;
    ~FD() { if (fd >= 0) close(fd); }
    void finish() {
        int n = fd;
        fd = -1;
        check(close(n) == 0, "close");
    }
};
static const string stock = "7.4.0-rc6-command-pi5-r28", previous = stock + "-boardup2", tag = stock + "-boardup3";
static const string prefix = "command-valve-cfba644e8a2d";
static const string image = "/var/lib/command-os/dual-boot/Command.img";
static constexpr uint64_t kernelBytes = 27414987, MiB = 1048576;
static const string kernelHash = "fabf730374b8610a6c1e64712644e3e21124386a852655f0a12f10c45032f884";
static const string listHash = "08fa757b736bbe1987fce81bb6b6a0ff55d1b40111f199e0fd50f8e9305e94c1";
#ifdef FIXTURE
static const fs::path root = fs::current_path();
static const uid_t owner = geteuid();
static const string originalHash = FIXTURE_HASH;
static const string omHash = FIXTURE_OM;
static bool fail(const string& where) {
    auto test = getenv("INJECT");
    return test && where == test;
}
#else
static const fs::path root = "/";
static const uid_t owner = 0;
static const string originalHash = "2e9aae13d7149d42a58bd897db213e103ddac28c61ee3e21f5527ca8eb66678f";
static const string omHash = "5456492c9f58db1bd5d934ff9183e63f0404729728bab75edbd8687c93af375b";
static constexpr bool fail(const char*) { return false; }
#endif
static const auto fat = root/"boot/firmware", base = fat/prefix, input = root/"run/boardup3";
static const auto mods = root/"mnt/usr/lib/modules", part = mods/".boardup3.partial";
static const auto target = base/"BUP2.IMG", temporary = base/"BUP2.TMP";
static const auto sel = fat/"tryboot.txt", armTmp = fat/"BUP2.NEW", backup = fat/"BUP2.BAK";
static string digest(const string &s) {
    unsigned char bytes[32];
    size_t size = 0;
    check(EVP_Q_digest(nullptr,"SHA256",nullptr,s.data(),s.size(),bytes,&size)==1 &&
          size == sizeof(bytes), "sha256");
    string out;
    const char *hex = "0123456789abcdef";
    for (auto b: bytes) { out += hex[b>>4]; out += hex[b&15]; }
    return out;
}
static struct stat info(const fs::path &p) {
    struct stat s{};
    check(!lstat(p.c_str(), &s) && !S_ISLNK(s.st_mode) && s.st_uid == owner &&
          fs::canonical(p)==p, "identity "+p.string());
    return s;
}
static void directory(const fs::path &p) {
    auto st=info(p);
    check(S_ISDIR(st.st_mode) && !(st.st_mode&0022), "directory "+p.string());
}
static bool absent(const fs::path &p) {
    struct stat s{};
    if (!lstat(p.c_str(),&s)) return false;
    check(errno==ENOENT, "lookup");
    return true;
}
static string readfile(const fs::path &p, size_t limit=32*MiB) {
    auto a = info(p);
    check(S_ISREG(a.st_mode) && a.st_nlink==1 && !(a.st_mode&0022) &&
          uint64_t(a.st_size)<=limit, "unsafe file "+p.string());
    FD f(open(p.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));
    struct stat b{};
    check(!fstat(f.fd,&b) && a.st_dev==b.st_dev && a.st_ino==b.st_ino,"changed file");
    string out(a.st_size,'\0');
    for (size_t n=0;n<out.size();) {
        auto r=read(f.fd,out.data()+n,out.size()-n);
        if (r<0 && errno==EINTR) continue;
        check(r>0,"short read"); n+=r;
    }
    char c;
    check(read(f.fd,&c,1)==0,"trailing data");
    return out;
}
static string pinned(const fs::path &p, const string &hash, size_t limit=32*MiB) {
    auto data = readfile(p,limit);
    check(digest(data)==hash,"hash "+p.string());
    return data;
}
[[maybe_unused]] static string line(const fs::path &p) {
    std::ifstream in(p); string s;
    check(bool(std::getline(in,s)) && !s.empty(),"missing identity");
    return s;
}
#ifndef FIXTURE
static void device(const string &id, const string &node) {
    check(fs::canonical("/dev/disk/by-partuuid/"+id)==node &&
          fs::is_block_file(node),"partition id");
}
static string mountAt(const string &at, const string &type, bool write, bool isolate) {
    std::ifstream file("/proc/self/mountinfo");
    string row,dev;
    auto st=info(at);
    string key=std::to_string(major(st.st_dev))+":"+std::to_string(minor(st.st_dev));
    while (std::getline(file,row)) {
        std::istringstream f(row);
        string id,parent,mm,sub,path,opts,field,kind,node;
        check(bool(f>>id>>parent>>mm>>sub>>path>>opts),"mount record");
        if (isolate && path.starts_with(at+"/")) check(false,"nested mount");
        if (path!=at && !(isolate && mm==key)) continue;
        while (f>>field && field!="-") {}
        check(bool(f>>kind>>node) && kind==type && dev.empty() && mm==key &&
              path==at && sub=="/","mount mismatch");
        check(!write || (","+opts+",").find(",rw,")!=string::npos,"read-only target");
        if (at=="/mnt") {
            for (string req: {"nosuid","noexec","nodev",write?"rw":"ro"})
                check((","+opts+",").find(","+req+",")!=string::npos,"Command flags");
        }
        dev=node;
    }
    check(file.eof() && !dev.empty(),"missing mount");
    return dev;
}
static void host(const string &uuid, bool restore, bool writeModules, bool writeFat) {
    check(!geteuid() && uuid.size()==36 && line("/proc/sys/kernel/random/boot_id")==uuid,
          "boot id or uid");
    check(!fs::equivalent("/proc/self/ns/mnt","/proc/1/ns/mnt"),"need private namespace");
    device("1b61c9a4-01","/dev/mmcblk0p1");device("1b61c9a4-02","/dev/mmcblk0p2");
    check(mountAt("/","ext4",false,false)=="/dev/mmcblk0p2" &&
          mountAt(fat,"vfat",writeFat,true)=="/dev/mmcblk0p1" &&
          info(fat).st_dev==makedev(179,1) && info("/").st_dev==makedev(179,2),"carrier");
    if (restore) return;
    auto loop=mountAt("/mnt","ext4",writeModules,true);
    check(loop.starts_with("/dev/loop") && loop.size()>9 &&
          loop.find_first_not_of("0123456789",9)==string::npos &&
          fs::is_block_file(loop),"offset loop");
    auto sys=fs::path("/sys/class/block")/fs::path(loop).filename();
    check(line(sys/"loop/backing_file")==image && line(sys/"loop/offset")=="272629760" &&
          line(sys/"loop/sizelimit")=="128849018880" && line(sys/"size")=="251658240" &&
          line(sys/"ro")== (writeModules?"0":"1"),"loop settings");
    for(int fd: {7,8}) {
        string name=fd==7?image:"/var/lib/command-os/dual-boot/Home.img";
        auto a=info(name);
        struct stat b{};
        check(S_ISREG(a.st_mode) && a.st_nlink==1 && (a.st_mode&0777)==0600 &&
              a.st_dev==makedev(179,2) && a.st_size==(fd==7?129121648640LL:130188607488LL) &&
              !fstat(fd,&b) && b.st_dev==a.st_dev && b.st_ino==a.st_ino,"image identity");
        std::ifstream fdinfo("/proc/self/fdinfo/"+std::to_string(fd));string row;
        bool locked=false;
        while (std::getline(fdinfo,row))
            if (row.starts_with("lock:") && row.find("FLOCK")!=string::npos &&
                row.find("WRITE")!=string::npos) locked=true;
        check(locked,"unlocked image");
    }
    FD loopfd(open(loop.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW));
    loop_info64 status{};
    struct stat node{};
    check(!fstat(loopfd.fd,&node) && node.st_rdev==info("/mnt").st_dev &&
          !ioctl(loopfd.fd,LOOP_GET_STATUS64,&status) &&
          status.lo_inode==info(image).st_ino && status.lo_device==info(image).st_dev &&
          status.lo_offset==272629760 && status.lo_sizelimit==128849018880 &&
          bool(status.lo_flags&LO_FLAGS_READ_ONLY)==!writeModules,"attached image");
    unsigned char super[128]{};
    const unsigned char want[]={0xc6,0xad,0xb2,0x6d,0xd0,0xb8,0x42,0x6b,
                                0xb6,0x16,0x61,0xa1,0xaf,0xc9,0xaf,0x15};
    check(pread(loopfd.fd,super,sizeof super,1024)==sizeof super &&
          super[56]==0x53 && super[57]==0xef && !memcmp(super+104,want,16),
          "ext4 identity");
    unsigned char mbr[512];
    check(pread(7,mbr,sizeof mbr,0)==512,"read MBR");
    auto le=[&](int i){uint32_t v; memcpy(&v,mbr+i,4); return v;};
    check(le(440)==0x434d4435 && mbr[466]==0x83 && le(470)==532480 &&
          le(474)==251658240 && mbr[510]==85 && mbr[511]==170,"MBR");
    check(fs::canonical(root/"mnt/lib/modules")==mods && info(mods).st_ino==162915 &&
          info(mods/stock).st_ino==2359888,"module root");
}
#endif

static uint64_t freeSpace(const fs::path &p, bool isFat) {
    struct statvfs s{};
    check(!statvfs(p.c_str(), &s),"statvfs");
#ifndef FIXTURE
    check(s.f_frsize==(isFat?2048:4096),"allocation unit");
    if (isFat) check(s.f_blocks==261115,"unexpected FAT size");
    else check(s.f_favail>=1024,"low inodes");
#else
    if (fail(isFat?"fat-low":"root-low")) return 0;
#endif
    return s.f_bavail*s.f_frsize;
}
static void syncDir(const fs::path &p) {
    FD dir(open(p.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
    check(!fsync(dir.fd),"directory sync");
}
static void put(const fs::path &p,const string &data) {
    check(absent(p),"collision "+p.string());
    FD f(open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0644));
    for (size_t n=0;n<data.size();) {
        auto count=std::min(size_t(MiB),data.size()-n);
        if (fail("short")) count=std::min(count,size_t(301));
        auto r=write(f.fd,data.data()+n,count);
        if (r<0 && errno==EINTR) continue;
        check(r>0,"write refused");
        n+=r;
        check(!fail("partial") && !(fail("arm-partial") && p==armTmp),"partial write");
    }
    check(!fail("sync") && fsync(f.fd)==0,"sync");
    f.finish();
    syncDir(p.parent_path());
    check(!fail("readback") && readfile(p)==data,"readback");
}
static void publish(const fs::path &p,const fs::path &q, bool replace=false) {
    check(p.parent_path()==q.parent_path(),"cross directory");
    check(!fail("before-publish"),"before publish");
    if (replace) check(rename(p.c_str(),q.c_str())==0,"replace");
    else check(renameat2(AT_FDCWD,p.c_str(),AT_FDCWD,q.c_str(),RENAME_NOREPLACE)==0,
               "publish");
    check(!fail("after-publish"),"post-publication");
    syncDir(q.parent_path());
    check(absent(p),"temporary remained");
}
static void modules(const fs::path &tree,const string &rel,bool copy=false) {
    auto raw=pinned(input/"modules.sha",listHash,64*1024);
    std::istringstream in(raw);
    std::map<fs::path,string> expected;
    std::set<fs::path> dirs;
    string hash,name;
    while (in>>hash>>name) {
        string head="./"+rel+"/";
        if (!name.starts_with(head)) continue;
        auto path=fs::path(name.substr(head.size()));
        check(expected.emplace(path,hash).second,"manifest duplicates");
        for (auto d=path.parent_path(); !d.empty(); d=d.parent_path()) dirs.insert(d);
    }
    check(expected.size()==137 && dirs.size()==68,"manifest count");
    const bool installed = rel==stock;
    if (installed) {
        check(tree==mods/stock && !copy,"stock location");
        expected.emplace("config","31221eb3125018a977306bc1568f91ad30052b6f7f5e5c751d230aa37947bff4");
        expected.emplace("command-kernel.sha256","cfba644e8a2de14b8861f0c96d9af69f8148b69a542ea22b24f600de3602d1ca");
        check(expected.size()==139,"stock manifest");
    }
    auto identity=info(tree);
    directory(tree);
    size_t files=0,nDirs=0,ko=0;
    for (const auto &entry:fs::recursive_directory_iterator(tree)) {
        auto path=entry.path();
        auto st=info(path);
        check(st.st_dev==identity.st_dev,"nested device");
        auto relpath=path.lexically_relative(tree);
        if (S_ISDIR(st.st_mode)) {
            check(dirs.contains(relpath) && (st.st_mode&07777)==0755,"module directory");
            ++nDirs;
        } else {
            check(S_ISREG(st.st_mode) && expected.contains(relpath) &&
                  (st.st_mode&07777)==0644 && st.st_nlink==1,"module metadata");
            if (installed && (relpath=="config" || relpath=="command-kernel.sha256"))
                check(st.st_gid==(owner==0 ? 0 : getegid()),"stock metadata group");
            ++files;
        }
    }
    check(files==(installed?139u:137u) && nDirs==68 && (identity.st_mode&07777)==0755,"incomplete tree");
    if (copy) {
        check(fs::create_directory(part),"tree collision");
        for (const auto &d:dirs) check(fs::create_directory(part/d),"directory collision");
    }
    for (const auto &[file,sha]:expected) {
        auto buf=pinned(tree/file,sha);
        if (file.extension()==".ko") {
            check(buf.ends_with("~Module signature appended~\n") &&
                  buf.find("vermagic="+rel+" ")!=string::npos,"module identity");
            ++ko;
        }
        if (copy) put(part/file,buf);
    }
    check(ko==123,"module count");
    if (copy) {
        for(auto d=dirs.rbegin();d!=dirs.rend();++d) syncDir(part/ *d);
        syncDir(part); syncDir(mods);
    }
}
static void firmware() {
    check(absent(fat/"autoboot.txt"),"unexpected autoboot");
    directory(base);
    check(info(base).st_dev==info(fat).st_dev,"prefix device");
#ifndef FIXTURE
    pinned(fat/"config.txt","70d226d49468899e7d307c222877524d6795a370dfd5c4602eb4557cf2bad1d7");
    pinned(fat/"cmdline.txt","f07ae4ee88eb6b0d9f62f10dcc97ca8f29742c38169724d0ef571e2649b26b21");
    pinned(base/"overlays/README","1bd21565f73d9256a610b1b2b2eee4713a35be40cdc914d6a1c125976efca9dc");
    pinned(base/"cmdline.txt","3d8be60ccaa0b6e2017f01dddfdf1afbfd5e3450f68d6c7e53720a6353e4e6a3");
#else
    pinned(fat/"config.txt",digest("stock-default\n"));
#endif
    pinned(base/"omtry.txt",omHash,4096);
    pinned(base/"kernel8.img","cd598aca995a0d91f9efb2983713e16e6a0ac5cd4eb53560edeb009b6821f9c4");
    pinned(base/"initrd.gz","c7a7b54594c0e9ff4b00da7b53bc4884ee74aa2dc19bb12a0d0fae6841070a40");
    pinned(base/"bcm2712-d-rpi-5-b.dtb","9c93d7901985b108f9da1d354a1ead391c39b3a0b4081dbbc230815596eeb899");
    pinned(base/"bcm2712-rpi-5-b.dtb","1642d49ee954895842fc02820af8aa9e5957fa1c3cd19d915a2c040e1b35b1f3");
}
static string derive(string s) {
    const string field="kernel=kernel8.img";
    size_t pos=string::npos;
    for (size_t start=0; start<s.size();) {
        size_t stop=s.find('\n',start);
        auto entry=s.substr(start,stop-start);
        if (!entry.empty() && entry.back()=='\r') entry.pop_back();
        if (entry.starts_with("kernel=")) {
            check(pos==string::npos && entry==field && stop!=string::npos,"selector form");
            pos=start;
        }
        if (stop==string::npos) break;
        start=stop+1;
    }
    check(pos!=string::npos,"selector form");
    s.replace(pos,field.size(),"kernel=BUP2.IMG");
    return s;
}
static const auto vault = root/"root/command-boardup3";
static const auto saved = vault/"boardup2.img";
static const string nextHash="d12096406a1112a49f052afff0ac815caf419a1c3285a67102b5e93c2101abfb";
static constexpr size_t nextBytes=27414023;
static void reserve() {
    check(freeSpace(fat,true)>=4*MiB+2048, "FAT reserve including restore");
    check(freeSpace(vault,false)>2048*MiB+32*MiB,"carrier reserve");
}
static void fixedPaths() {
    directory(input); directory(vault); directory(fat);
    for (const auto &d: {input,vault})
        check((info(d).st_mode&07777)==0700,"private path");
    check(info(vault).st_dev==info(root).st_dev,"backup volume");
    firmware();
    auto original=pinned(backup,originalHash,4096);
    auto armed=readfile(sel,4096);
    check(armed==derive(original),"selector changed");
#ifndef FIXTURE
    check(digest(armed)=="eca968a59e5e15308a3fb14fad614dd4076cd2f261d5957876dafe8012872177",
          "selector hash");
#endif
    check(absent(armTmp)&&absent(temporary)&&absent(fat/"BUP2.IMG")&&absent(fat/"BUP2.TMP"),"residue");
    check(info(target).st_dev==info(base).st_dev,"slot volume");
    reserve();
}
static string copies(bool needSaved) {
    auto existing=pinned(input/"boardup2.img",kernelHash,kernelBytes);
    check(existing.size()==kernelBytes,"old length");
    if (needSaved) {
        check(info(saved).st_dev==info(vault).st_dev &&
              (info(saved).st_mode&07777)==0600 &&
#ifndef FIXTURE
              info(saved).st_dev!=info(input/"boardup2.img").st_dev &&
#endif
              !fail("copies"),
              "backup independence");
        check(pinned(saved,kernelHash,kernelBytes)==existing,"backup comparison");
    }
    return existing;
}
static void overwrite(const string &before,const string &data) {
    check(before.size()>=nextBytes && before.size()<=kernelBytes,"slot extent");
    auto id=info(target);
    FD f(open(target.c_str(),O_RDWR|O_CLOEXEC|O_NOFOLLOW));
    struct stat st{};
    check(!flock(f.fd,LOCK_EX|LOCK_NB) && !fstat(f.fd,&st) &&
          st.st_dev==id.st_dev && st.st_ino==id.st_ino && st.st_nlink==1 &&
          id.st_size==off_t(before.size()) && readfile(target)==before,"slot changed");
    for(size_t n=0;n<data.size();) {
        const auto chunk=std::min(data.size()-n,fail("short")?size_t(307):size_t(MiB));
        const auto wrote=pwrite(f.fd,data.data()+n,chunk,n);
        if(wrote<0 && errno==EINTR) continue;
        check(wrote>0,"slot write");
        n+=wrote;
        check(!fail("partial"),"interrupted slot");
    }
    check(!fail("sync")&&!fsync(f.fd),"data sync");
    auto bytes=readfile(target);
    check(bytes.compare(0,data.size(),data)==0&&!fail("readback"),"prefix readback");
    if (data.size()<before.size()) {
        check(!fail("truncate")&&!ftruncate(f.fd,data.size()),"length change");
        check(!fsync(f.fd),"length sync");
    }
    f.finish();
    syncDir(base);
    check(!fail("final")&&readfile(target)==data,"final slot");
}
static void run(const string &phase,const string &uuid,const string &approved) {
    const bool pre=phase=="preflight", save=phase=="backup", install=phase=="modules",
        change=phase=="kernel", verify=phase=="verify", restore=phase=="restore",
        repair=phase=="repair", old=phase=="verify-old";
    check(pre||save||install||change||verify||restore||repair||old,"unknown phase");
    const bool recovery=restore||repair||old;
    auto guard=[&]() {
#ifndef FIXTURE
        host(uuid,recovery,install,change||restore||repair);
#else
        check(root.string().starts_with("/dev/shm/board-test.") &&
              uuid=="synthetic" && !fail("identity"),"fixture identity");
#endif
        fixedPaths();
    };
    guard();
    FD lock(open(vault.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
    check(!flock(lock.fd,LOCK_EX|LOCK_NB),"busy");
    auto prior=copies(!pre&&!save);
    auto current=pinned(target,approved,kernelBytes);
    if (repair) {
        check(approved!=kernelHash && approved!=nextHash,"use normal phase");
        auto next=pinned(input/"kernel8.img",nextHash,nextBytes);
        check(current.size()>=nextBytes,"shorter than either release");
        // Accept only bytes from the two approved releases at the same offset.
        for(size_t i=0;i<current.size();i++)
            if(current[i]!=prior[i] && (i>=next.size() || current[i]!=next[i]))
                throw std::runtime_error("unrelated bytes");
    } else check(approved==((verify||restore)?nextHash:kernelHash),"wrong phase pin");
    if(pre||save) check(absent(saved),"backup already exists");
    if(!recovery) {
        directory(mods);
        check(info(mods).st_dev==info(root/"mnt").st_dev &&
              freeSpace(mods,false)>2048*MiB+16*MiB,"Command reserve or identity");
        modules(mods/stock,stock);
        modules(mods/previous,previous);
        check(absent(part),"partial tree");
        if(pre||save||install) {
            check(absent(mods/tag),"release exists");
            modules(input/"modules"/tag,tag);
        } else modules(mods/tag,tag);
        auto next=pinned(input/"kernel8.img",nextHash,nextBytes);
        check(next.size()==nextBytes,"candidate length");
        guard();
        if(save) {
            umask(0077);put(saved,prior);umask(0022);
        } else if(install) {
            modules(input/"modules"/tag,tag,true);
            modules(part,tag);
            guard();
            publish(part,mods/tag);
            modules(mods/tag,tag);
        } else if(change) {
            copies(true);overwrite(current,next);
        }
    } else if(restore||repair) {
        guard();copies(true);overwrite(current,prior);
    }
    guard();
    if(!pre) copies(true);
    const auto &want=(change||verify)?nextHash:kernelHash;
    pinned(target,want,kernelBytes);
    std::cout<<"PHASE_OK "<<phase<<" slot="<<want<<" fat_free="<<freeSpace(fat,true)<<"\n";
}
int main(int argc,char **argv) try {
    check(argc==4,"expected phase boot-id expected-slot-digest");
    umask(0022);
    run(argv[1],argv[2],argv[3]);
    return 0;
} catch(const std::exception &e) {
    std::cerr<<"HOLD "<<e.what()<<"\n";
    return 1;
}

