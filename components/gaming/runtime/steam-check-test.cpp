#define STEAM_CHECK_TEST
#include "steam-check.cpp"

template<class F> static void rejects(F test) {
    try {test();} catch (const exception &) {return;}
    throw runtime_error("invalid input accepted");
}

int main() {
    (void)&client;
    Volume data{1,false,512*MiB,100}, tmp{2,true,512*MiB,100};
    Budget one;
    one.charge(data,200*MiB,90);
    rejects([&]{auto b=one;b.charge(data,57*MiB,1);});
    rejects([&]{auto b=one;b.charge(data,1,11);});
    one.charge(tmp,128*MiB,50);
    one.finish(640*MiB);
    rejects([&]{one.finish(640*MiB-1);});
    rejects([]{(void)add(UINT64_MAX,1);});
    rejects([]{(void)number("-1");});
    rejects([]{(void)number("1234x");});
    const string listing =
        "drwxr-xr-x 0/0 0 2026-12-20 10:00 ./steamrtarm64/\n"
        "-rwxr-xr-x 0/0 1 2026-12-20 10:00 ./steamrtarm64/steam\n"
        "-rwxr-xr-x 0/0 1 2026-12-20 10:00 ./steamrtarm64/steamwebhelper\n"
        "-rw-r--r-- 0/0 1 2026-12-20 10:00 ./steamrtarm64/steamclient.so\n"
        "drwxr-xr-x 0/0 0 2026-12-20 10:00 ./linuxarm64/\n"
        "-rw-r--r-- 0/0 2 2026-12-20 10:00 ./linuxarm64/steamclient.so\n"
        "lrwxrwxrwx 0/0 0 2026-12-20 10:00 ./linuxarm64/client -> ../steamrtarm64/steam\n";
    istringstream input(listing);
    auto inv=read_archive(input);
    require(inv.size==5 && inv.items.size()==7,"wrong inventory");
    for (const string bad : {"../out","/out","linuxarm64/client/sub","linuxarm64/steamclient.so","not-listed/file"}) {
        rejects([&]{istringstream stream(listing+"-rw-r--r-- 0/0 0 d t ./"+bad+"\n");read_archive(stream);});
    }
    rejects([&]{istringstream stream(listing+"lrwxrwxrwx 0/0 0 d t ./out -> ../bad\n");read_archive(stream);});
    rejects([&]{istringstream stream(listing+"malformed\n");read_archive(stream);});
    char scratch[]="/tmp/steam-check-test.XXXXXXXX";
    require(mkdtemp(scratch),"mkdtemp failed");
    {
        const fs::path home=fs::path(scratch)/"home", cfg=home/".local/share/Steam/Steam.cfg";
        check_intel_profile(home);
        fs::create_directories(cfg.parent_path());
        fs::create_directories(home/".steam");
        ofstream(home/".steam/registry.vdf")<<"keep";
        ofstream(cfg)<<"# normal\n";
        check_intel_profile(home);
        ofstream(cfg,ios::app)<<"# OOBE Inhibit factory setup";
        rejects([&]{check_intel_profile(home);});
        string contents;
        require((ifstream(home/".steam/registry.vdf")>>contents) && contents=="keep" &&
                fs::file_size(cfg)==string("# normal\n# OOBE Inhibit factory setup").size(),"profile changed");
        fs::remove(cfg);
        fs::create_directory(cfg);
        rejects([&]{check_intel_profile(home);});
        auto steam=cfg.parent_path(), archive=home/"vendor.tar.xz";
        ofstream(archive)<<"12345";
        require(recovery_growth(steam,archive)==5,"missing recovery budget");
        auto dest=steam/"bootstrap.tar.xz";
        ofstream(dest)<<"12";
        require(recovery_growth(steam,archive)==3,"wrong recovery growth");
        fs::copy_file(archive,dest,fs::copy_options::overwrite_existing);
        require(!recovery_growth(steam,archive),"duplicate recovery budget");
        fs::remove(dest);
        fs::create_symlink(archive,dest);
        rejects([&]{recovery_growth(steam,archive);});
        for(auto name:{"steamrt64/steam","ubuntu12_32/steam"}) {
            auto path=steam/name;
            fs::create_directories(path.parent_path());
            ofstream(path)<<"client";
            chmod(path.c_str(),0600);
            require(!intel_installed(steam),"non-executable client");
            chmod(path.c_str(),0700);
            require(intel_installed(steam),"missed Intel client");
            fs::remove(path);
        }
        fs::remove_all(home);
    }
    const fs::path root(scratch), bin=root/"steamrtarm64/steam", lib=root/"linuxarm64/steamclient.so", link=root/"linuxarm64/client";
    fs::create_directories(bin.parent_path());
    fs::create_directories(lib.parent_path());
    ofstream(bin) << 'x';
    chmod(bin.c_str(),0700);
    fs::copy_file(bin,bin.parent_path()/"steamwebhelper");
    fs::copy_file(bin,bin.parent_path()/"steamclient.so");
    chmod((bin.parent_path()/"steamclient.so").c_str(),0600);
    ofstream(lib) << "xy";
    fs::create_symlink("../steamrtarm64/steam",link);
    inv.verify(root);
    auto compare = [&](string bytes) {
        unique_ptr<FILE,int(*)(FILE*)> input(tmpfile(),fclose);
        require(input && fwrite(bytes.data(),1,bytes.size(),input.get())==bytes.size(),"test stream");
        rewind(input.get());
        inv.compare_stream(root,input.get());
    };
    compare("xxxxy");
    ofstream(lib)<<"xz";
    inv.verify(root);
    rejects([&]{compare("xxxxy");});
    ofstream(lib)<<"xy";
    rejects([&]{compare("xxxx");});
    rejects([&]{compare("xxxxy!");});
    compare("xxxxy");
    fs::remove(link);
    rejects([&]{inv.verify(root);});
    fs::create_symlink("steamclient.so",link);
    rejects([&]{inv.verify(root);});
    fs::remove(link);
    fs::create_symlink("../steamrtarm64/steam",link);
    ofstream(lib) << 'x';
    rejects([&]{inv.verify(root);});
    ofstream(lib) << "xy";
    chmod(bin.c_str(),0600);
    rejects([&]{inv.verify(root);});
    chmod(bin.c_str(),0700);
    ofstream(root/"unexpected") << 'x';
    rejects([&]{inv.verify(root);});
    fs::remove(root/"unexpected");
    inv.verify(root);
    fs::remove_all(root);
    cout<<"PASS shared volumes, memory limits, malformed inventory, interrupted and restored staging\n";
}
