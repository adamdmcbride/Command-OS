// Unprivileged Linux client checks. Never start Steam or edit a live profile here.
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <linux/magic.h>
#include <unistd.h>
#include <array>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;
using namespace std;
using Bytes = uint64_t;
constexpr Bytes MiB = 1024 * 1024;
constexpr Bytes reserve = 256 * MiB;
constexpr Bytes updater = 4096 * MiB; // More than the 4,017,268 KiB exhausted in the Intel trial.

static void require(bool ok, const string &message) {
    if (!ok) throw runtime_error(message);
}
static Bytes number(string_view s) {
    Bytes n{};
    auto [end, ec] = from_chars(s.data(), s.data()+s.size(), n);
    require(ec == errc{} && end == s.data()+s.size(), "invalid byte count");
    return n;
}
static Bytes add(Bytes a, Bytes b) {
    require(a <= UINT64_MAX-b, "size overflow");
    return a+b;
}
struct Volume {
    dev_t device;
    bool ram;
    Bytes available, inodes;
};
static Volume volume(fs::path path) {
    require(path.is_absolute(), "expected absolute storage path");
    while (!fs::exists(path)) {
        require(!fs::is_symlink(path) && path != path.root_path(), "missing storage target");
        path = path.parent_path();
    }
    struct stat st{};
    struct statfs type{};
    struct statvfs info{};
    require(!stat(path.c_str(), &st) && S_ISDIR(st.st_mode) &&
            !statfs(path.c_str(), &type) && !statvfs(path.c_str(), &info) &&
            !(info.f_flag & ST_RDONLY) && !access(path.c_str(), W_OK|X_OK),
            "Steam needs a writable directory at " + path.string());
    return {st.st_dev, type.f_type == TMPFS_MAGIC, fs::space(path).available,
            info.f_files ? info.f_favail : UINT64_MAX};
}
static Bytes memory() {
    ifstream input("/proc/meminfo");
    string line;
    while (getline(input, line)) {
        istringstream row(line);
        string key, unit;
        Bytes kb;
        if (row >> key >> kb >> unit && key == "MemAvailable:" && unit == "kB" && kb <= UINT64_MAX/1024)
            return kb*1024;
    }
    throw runtime_error("cannot measure available memory");
}
struct Budget {
    struct Need { Bytes bytes = 0, files = 0; };
    map<dev_t,Need> totals;
    Bytes ram = 0;
    void charge(Volume v, Bytes bytes, Bytes files) {
        auto &n = totals[v.device];
        n.bytes = add(n.bytes, bytes);
        n.files = add(n.files, files);
        if (v.ram) ram = add(ram,bytes);
        require(n.files <= v.inodes && add(n.bytes,reserve) <= v.available,
                "insufficient Steam storage (need " + to_string(add(n.bytes,reserve)) +
                " bytes and " + to_string(n.files) + " free entries, have " +
                to_string(v.available) + " bytes and " + to_string(v.inodes) + " entries)");
    }
    void finish(Bytes available) const {
        require(available >= add(ram,512*MiB), "insufficient RAM for Steam and temporary files");
    }
};

static bool relative_name(const fs::path &p) {
    if (p.empty() || p.is_absolute() || p.native().find_first_of("\\\r\n\t") != string::npos) return false;
    for (const auto &part : p)
        if (part == ".." || part == "." || part.empty()) return false;
    return p.lexically_normal() == p;
}
struct Item {
    char type;
    Bytes bytes;
    fs::path link;
    bool executable;
};
struct Inventory {
    map<fs::path,Item> items;
    vector<fs::path> order;
    Bytes size = 0;
    void insert(fs::path path, Item entry) {
        require(relative_name(path) && items.size() < 250000 &&
                items.emplace(path,entry).second, "unsafe or duplicate member: " + path.string());
        if (entry.type == '-') order.push_back(path);
        if (entry.type == 'l')
            require(!entry.link.is_absolute() && !entry.link.empty() &&
                    relative_name((path.parent_path()/entry.link).lexically_normal()),
                    "unsafe link: " + path.string());
        size = add(size,entry.bytes);
    }
    void check_tree() const {
        require(!items.empty(),"empty Steam inventory");
        for (const auto &[name,item] : items) {
            const auto parent = name.parent_path();
            if (!parent.empty()) {
                auto p = items.find(parent);
                require(p != items.end() && p->second.type == 'd', "unsafe archive parent: "+name.string());
            }
        }
        for (const string name : {"steamrtarm64/steam","steamrtarm64/steamwebhelper",
                                  "steamrtarm64/steamclient.so","linuxarm64/steamclient.so"}) {
            auto it = items.find(name);
            require(it != items.end() && it->second.type == '-' && it->second.bytes &&
                    (name.ends_with(".so") || it->second.executable), "missing client component: " + name);
        }
    }
    void verify(const fs::path &root) const {
        require(fs::is_directory(fs::symlink_status(root)), "expected real staging directory");
        // Parents precede children in the path map. Never descend through a substituted link.
        for (const auto &[name,item] : items) {
            auto path = root/name;
            struct stat st{};
            require(!lstat(path.c_str(), &st) && st.st_uid == getuid(), "missing or foreign: "+name.string());
            const bool valid = item.type == 'd' ? S_ISDIR(st.st_mode) :
                item.type == 'l' ? S_ISLNK(st.st_mode) && fs::read_symlink(path) == item.link :
                S_ISREG(st.st_mode) && st.st_nlink == 1 && Bytes(st.st_size) == item.bytes &&
                bool(st.st_mode & S_IXUSR) == item.executable;
            require(valid,"wrong type, size, executable bit or target: "+name.string());
        }
        size_t count = 0;
        for ([[maybe_unused]] const auto &entry : fs::recursive_directory_iterator(root)) ++count;
        require(count == items.size(), "unexpected files in Steam staging directory");
    }
    // GNU tar -xO streams the regular members in archive order. Check the
    // staged bytes directly, including equal-size damage, without another
    // expanded copy. The metadata and link checks above must run first.
    void compare_stream(const fs::path &root, FILE *input) const {
        array<char,65536> expected,actual;
        for (const auto &name : order) {
            ifstream file(root/name,ios::binary);
            require(bool(file),"cannot open "+name.string());
            auto remaining = items.at(name).bytes;
            while (remaining) {
                auto n = min<Bytes>(remaining,expected.size());
                require(fread(expected.data(),1,n,input)==n &&
                        file.read(actual.data(),n) && !memcmp(expected.data(),actual.data(),n),
                        "Steam content differs: "+name.string());
                remaining -= n;
            }
            require(file.peek()==EOF && !file.bad(),"Steam file grew: "+name.string());
        }
        require(fgetc(input)==EOF && !ferror(input),"unexpected trailing Steam data");
    }
    void compare_frame(const fs::path &root) const {
        int pipefd[2];
        require(pipe(pipefd)==0,"cannot open Steam comparison pipe");
        unique_ptr<FILE,int(*)(FILE*)> stream(fdopen(pipefd[0],"r"),fclose);
        if (!stream) {
            close(pipefd[0]);close(pipefd[1]);
            throw runtime_error("cannot read Steam comparison pipe");
        }
        pid_t child=fork();
        if (!child) {
            close(pipefd[0]);
            if (dup2(pipefd[1],STDOUT_FILENO)<0) _exit(126);
            if (pipefd[1]!=STDOUT_FILENO) close(pipefd[1]);
            const char *env[]={"PATH=/usr/bin","LC_ALL=C",nullptr};
            execle("/usr/bin/tar","tar","-xOf","/usr/lib/steam/steam.tar.zst",nullptr,env);
            _exit(127);
        }
        close(pipefd[1]);
        require(child>0,"cannot start Steam archive comparison");
        exception_ptr failure;
        try {compare_stream(root,stream.get());} catch(...) {failure=current_exception();}
        stream.reset();
        int status;
        while(waitpid(child,&status,0)<0)if(errno!=EINTR)throw runtime_error("cannot wait for tar");
        if(failure)rethrow_exception(failure);
        require(WIFEXITED(status)&&WEXITSTATUS(status)==0,"cannot read Steam Frame archive");
    }
};
// The factory Frame payload does not ship an .installed receipt. Use its complete
// GNU tar inventory, generated under LC_ALL=C with numeric owners and escaped names.
static Inventory read_archive(istream &input) {
    Inventory inv;
    string line;
    while (getline(input,line)) {
        istringstream row(line);
        string mode, owner, count, date, time, path, link;
        require(line.size() <= 16384 && bool(row >> mode >> owner >> count >> date >> time) &&
                mode.size() == 10 && getline(row >> ws,path) && path.starts_with("./") &&
                path.find('\\') == string::npos, "unrecognized Steam archive listing");
        char kind = mode.front();
        Bytes bytes = number(count);
        require(kind == '-' || ((kind == 'd' || kind == 'l') && bytes == 0), "unsupported archive member");
        if (path == "./" && kind == 'd') continue;
        path.erase(0,2);
        if (kind == 'd' && path.ends_with('/')) path.pop_back();
        if (kind == 'l') {
            auto pos = path.find(" -> ");
            require(pos != string::npos && pos == path.rfind(" -> "), "ambiguous archive link");
            link = path.substr(pos+4);
            path.resize(pos);
        }
        inv.insert(path,{kind,bytes,link,mode[3]=='x'});
    }
    require(input.eof(), "cannot read Steam inventory");
    inv.check_tree();
    return inv;
}
// SteamOS 3.9.8 steam-jupiter checks this fixed path, even when XDG_DATA_HOME
// points elsewhere. Its factory reset branch removes both Steam directories.
[[maybe_unused]] static void check_intel_profile(const fs::path &home) {
    const auto config = home/".local/share/Steam/Steam.cfg";
    if (!fs::exists(config)) return;
    require(fs::is_regular_file(config) && fs::file_size(config) <= MiB,
            "Inspect Steam.cfg before launching Steam.");
    ifstream input(config);
    string line;
    while (getline(input,line))
        require(!line.starts_with("# OOBE Inhibit"),
                "Steam.cfg requests a factory reset. Steam was not started. Back up the profile before continuing.");
    require(input.eof() && !input.bad(), "Cannot read Steam.cfg. Check the Steam profile before launch.");
}
[[maybe_unused]] static bool intel_installed(const fs::path &steam) {
    for (auto path:{"steamrt64/steam","ubuntu12_32/steam"})
        if (fs::is_regular_file(steam/path) && !access((steam/path).c_str(),X_OK)) return true;
    return false;
}
// The SteamOS Intel launcher copies its recovery tarball into the client
// even on a pre-provisioned installation. Budget for growth on that volume.
[[maybe_unused]] static Bytes recovery_growth(const fs::path &steam,const fs::path &archive) {
    if (!fs::exists(archive)) return 0;
    const auto dest=steam/"bootstrap.tar.xz";
    auto size=fs::file_size(archive);
    auto status=fs::symlink_status(dest);
    if (!fs::exists(status)) return size;
    require(fs::is_regular_file(status),"Inspect the Steam recovery archive before launch.");
    return size-min<Bytes>(size,fs::file_size(dest));
}
static void client(const fs::path &root, const fs::path &tmp, bool installed,Bytes recovery) {
    auto data = volume(root), scratch = volume(tmp);
    Budget b;
    b.charge(data, add(installed ? 256*MiB : updater,recovery), installed ? 128 : 16000);
    b.charge(scratch,128*MiB,128);
    b.finish(memory());
    if (installed && data.available < add(updater+reserve,recovery))
        cerr << "Steam update may need more space. Check storage before updating.\n";
    cout << "client=" << (installed?"present":"fresh") << " data_available=" << data.available
         << " tmp_available=" << scratch.available << " shared=" << (data.device==scratch.device)
         << " tmpfs_budget=" << b.ram << " recovery_growth=" << recovery << '\n';
}

#ifndef STEAM_CHECK_TEST
int main(int argc, char **argv) try {
    require(getuid() && getuid()==geteuid(), "run as the desktop user");
    string action = argc > 1 ? argv[1] : "";
    if (argc==3 && (action=="plan" || action=="verify")) {
        auto inv = read_archive(cin);
        fs::path root(argv[2]);
        const bool verify = action=="verify";
        if (verify) {
            inv.verify(root);
            inv.compare_frame(root);
        }
        else require(fs::is_empty(root), "expected empty staging directory");
        Budget b;
        // No second copy on publication. Reserve at least one block per entry.
        auto disk = volume(root);
        struct statvfs vfs{};
        require(!statvfs(root.c_str(),&vfs) && vfs.f_frsize <= MiB, "unsupported block size");
        Bytes overhead = inv.items.size()*max<Bytes>(4096,vfs.f_frsize);
        b.charge(disk,verify?0:add(inv.size,overhead),verify?10:inv.items.size()+10);
        b.finish(memory());
        cout << action << " entries=" << inv.items.size() << " bytes=" << inv.size << '\n';
    } else if ((argc==2 && action=="client") ||
               (argc==4 && action=="launch" && string(argv[2])=="/usr/bin/steam")) {
        const char *home = getenv("HOME"), *xdg = getenv("XDG_DATA_HOME");
        require(home && fs::path(home).is_absolute(), "missing home");
        auto data = xdg && *xdg ? fs::path(xdg) : fs::path(home)/".local/share";
        fs::path steam = fs::path(home)/".steam/steam";
        if (!fs::exists(steam)) steam = data/"Steam";
        const char *tmp = getenv("TMPDIR");
#ifdef __aarch64__
        bool installed = !access((steam/"steamrtarm64/steam").c_str(),X_OK);
        Bytes recovery = 0;
#else
        check_intel_profile(home);
        bool installed = intel_installed(steam);
        Bytes recovery = recovery_growth(steam,"/usr/lib/steam/bootstraplinux_ubuntu12_32.tar.xz");
#endif
        client(steam,tmp && *tmp ? tmp : "/tmp",installed,recovery);
        if (action=="launch") {
            cout.flush();
            execv(argv[2],argv+2);
            throw runtime_error("cannot start Steam");
        }
    } else throw runtime_error("usage: command-steam-check client | plan|verify ABSOLUTE_STAGE < inventory");
    return 0;
} catch (const exception &e) {
    cerr << "Steam check: " << e.what() << '\n';
    return 1;
}
#endif
