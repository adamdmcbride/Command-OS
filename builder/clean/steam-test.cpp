// From the repository root, supply the public package directory and an
// unused directory on ext4. Never point this at a Steam installation.
#define COMMAND_OFFLINE_STEAM
#define main command_builder
#include "main.cpp"
#undef main

template<class F> static void expect_error(string reason,F action) {
    try {action();}
    catch(const runtime_error& e) {
        if(string(e.what()).find(reason)!=string::npos)return;
        throw;
    }
    throw runtime_error("missed "+reason);
}

int main(int argc,char **argv) try {
    require(argc==3 && getuid()!=0,"run unprivileged with CACHE/intel NEW-DIRECTORY");
    auto cache=fs::absolute(argv[1]), out=fs::absolute(argv[2]);
    prepare_workspace(out);
    auto dest=out/"Steam";
    for(string bad:{"/abs","../../outside","one\\..\\two","x\nline"})
        expect_error("Steam path",[&]{steam_cache::relative(bad);});
    steam_cache::Tree unsafe;
    unsafe["link"]={"fixture",0,-2,0,0,0};
    unsafe["link/file"]={"fixture",1,0,0,0,0};
    expect_error("non-directory",[&]{steam_cache::plan(unsafe,out);});
    require(!unsetenv("TZ"),"unset timezone");
    expect_error("missing Steam package",[&]{steam_cache::prepare(out/"missing",dest);});
    require(!getenv("TZ"),"timezone leaked after failure");
    require(!setenv("TZ","UTC0",1),"set builder timezone");
    auto files=steam_cache::prepare(cache,dest);
    require(getenv("TZ")&&string(getenv("TZ"))=="UTC0","timezone leaked after staging");
    require(files.size()==13819,"wrong package set");
    expect_error("wrong Steam owner",[&]{steam_cache::readback(dest,files,0);});
    fs::permissions(dest,fs::perms::owner_write,fs::perm_options::remove);
    expect_error("inaccessible Steam directory",[&]{steam_cache::readback(dest,files);});
    fs::permissions(dest,fs::perms::owner_write,fs::perm_options::add);
    expect_error("existing Steam",[&]{steam_cache::prepare(cache,dest);});
    auto file=dest/"steam.sh";
    auto content=read_text(file);
    auto modified=content;
    modified.at(0)^=1;
    auto stamp=fs::last_write_time(file);
    write_text(file,modified);
    fs::last_write_time(file,stamp);
    expect_error("changed Steam data",[&]{steam_cache::readback(dest,files);});
    write_text(file,content);
    fs::last_write_time(file,stamp);
    write_text(dest/"unexpected","fixture");
    expect_error("extra Steam file",[&]{steam_cache::readback(dest,files);});
    fs::remove(dest/"unexpected");
    steam_cache::readback(dest,files);
    cout<<"PASS Intel bootstrap, timezone, ownership, directory access, existing destination, paths, same-size changes and extra files\n";
    fs::remove_all(dest);
    fs::remove(out);
    return 0;
} catch(const exception& e) {cerr<<"steam-test: "<<e.what()<<'\n';return 1;}
