// Optional Intel client for fresh disk images. Only the pinned public
// manifest and content-addressed Valve packages are sources.
#include <zip.h>
#include <openssl/evp.h>
#include <zlib.h>
#include <sys/statvfs.h>
#include <algorithm>
#include <array>
#include <iomanip>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>

namespace steam_cache {
const Path manifest="builder/clean/steamrt64.manifest";
const string pin="1cf4241fbb874b099329fc6b8bca3d7cb48df30ef926a5a921a88ded28f85541";
struct Package { Asset asset; uint64_t bytes; };
static vector<Package> packages() {
    verify(manifest,pin);
    // Parse the pinned VDF subset in source order, ignoring optional zipvz.
    istringstream text(read_text(manifest));
    string line,name;
    uint64_t size=0;
    vector<Package> result;
    while(getline(text,line)) {
        istringstream row(line);
        string field,value;
        if(!(row>>quoted(field)>>quoted(value)))continue;
        if(field=="file") {
            require(name.empty() && value.find(".zip.")!=string::npos &&
                    value.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789.")==string::npos,
                    "unexpected Steam package name");
            name=value;
        } else if(field=="size")size=stoull(value);
        else if(field=="sha2") {
            require(!name.empty() && size && value.size()==64,"incomplete Steam package");
            result.push_back({{name,value,"https://client-update.steamstatic.com/"+name},size});
            name.clear();
            size=0;
        }
    }
    require(result.size()==27&&name.empty(),"unexpected Steam package list");
    return result;
}
static Path relative(string name) {
    replace(name.begin(),name.end(),'\\','/');
    if(name.ends_with('/'))name.pop_back();
    Path p(name);
    require(!p.empty()&&!p.is_absolute()&&p.lexically_normal()==p&&
            name.find_first_of("\r\n")==string::npos,"unexpected Steam path "+name);
    for(auto& part:p)require(!part.empty()&&part!=".."&&part!=".","unsafe Steam path");
    return p;
}
struct Entry {
    string archive;
    zip_uint64_t index;
    int64_t size; // The client records directories as -1 and links as -2.
    time_t stamp;
    uint32_t crc;
    unsigned mode;
};
using Tree=map<Path,Entry>;
using Zip=unique_ptr<zip_t,decltype(&zip_discard)>;
static Zip open_zip(Path file) {
    Zip z(zip_open(file.c_str(),ZIP_RDONLY,nullptr),zip_discard);
    require(bool(z),"cannot open "+file.string());
    return z;
}
static Tree inventory(Path cache) {
    // Only the DOS timestamp conversion uses Valve's fixed UTC-8 zone.
    // Restore the builder's timezone before running other build commands.
    struct ZipTimezone {
        optional<string> previous;
        ZipTimezone() {
            if(auto tz=getenv("TZ"))previous=tz;
            require(!setenv("TZ","PST8",1),"Steam timestamp timezone");
            tzset();
        }
        ~ZipTimezone() {
            if(previous)setenv("TZ",previous->c_str(),1);
            else unsetenv("TZ");
            tzset();
        }
    } timezone_guard;
    Tree files;
    for(const auto& package:packages()) {
        const auto& a=package.asset;
        auto path=cache/a.name;
        require(fs::is_regular_file(fs::symlink_status(path)),"missing Steam package "+a.name);
        require(fs::file_size(path)==package.bytes,"wrong size for "+a.name);
        verify(path,a.sha);
        auto z=open_zip(path);
        auto n=zip_get_num_entries(z.get(),0);
        require(n>0&&n<100000,"invalid Steam archive");
        for(zip_int64_t i=0;i<n;i++) {
            zip_stat_t info{};
            zip_uint8_t host{};
            zip_uint32_t attr{};
            require(!zip_stat_index(z.get(),i,0,&info)&&info.name&&info.size<=UINT32_MAX&&
                    !zip_file_get_external_attributes(z.get(),i,0,&host,&attr),"missing ZIP metadata");
            string name=info.name;
            auto dst=relative(name);
            unsigned type=attr>>16;
            bool dir=name.ends_with('/')||S_ISDIR(type), link=S_ISLNK(type);
            require(!link||(!dir&&info.size>0&&info.size<4096),"invalid Steam link");
            unsigned mode=host==ZIP_OPSYS_UNIX && (type&0777)?type&0777:0755;
            files[dst]={a.name,zip_uint64_t(i),dir?-1:link?-2:int64_t(info.size),info.mtime,
                        dir?0:info.crc,mode};
        }
    }
    return files;
}
static void plan(const Tree& files,Path parent) {
    uint64_t bytes=0;
    for(const auto& [p,entry]:files) {
        for(auto dir=p.parent_path();!dir.empty();dir=dir.parent_path()) {
            auto found=files.find(dir);
            require(found==files.end()||found->second.size==-1,"non-directory Steam parent "+dir.string());
        }
        bytes+=max<int64_t>(0,entry.size)+4096;
    }
    struct statvfs v{};
    require(!statvfs(parent.c_str(),&v)&&(!v.f_files||v.f_favail>files.size()+1024),
            "insufficient Steam staging inodes");
    require(fs::space(parent).available>=bytes+1024ULL*1024*1024,"insufficient Steam staging space");
    cout<<"Steam files="<<files.size()<<" budget="<<bytes<<endl;
}
static void extract(zip_t *z,const Path& root,const Path& p,const Entry& entry) {
    auto dest=root/p;
    fs::create_directories(dest.parent_path());
    if(entry.size==-1){fs::create_directories(dest);return;}
    unique_ptr<zip_file_t,decltype(&zip_fclose)> input(zip_fopen_index(z,entry.index,0),zip_fclose);
    require(bool(input),"cannot extract "+p.string());
    string target;
    ofstream out;
    out.exceptions(ios::badbit|ios::failbit);
    if(entry.size>=0)out.open(dest,ios::binary);
    array<char,65536> block;
    auto crc=crc32(0,Z_NULL,0);
    int64_t total=0;
    for(;;) {
        auto n=zip_fread(input.get(),block.data(),block.size());
        require(n>=0,"ZIP read failed "+p.string());
        if(!n)break;
        total+=n;
        require(total<=(entry.size<0?4095:entry.size),"ZIP length mismatch");
        crc=crc32(crc,reinterpret_cast<Bytef*>(block.data()),n);
        if(entry.size<0)target.append(block.data(),n);
        else out.write(block.data(),n);
    }
    require(!zip_fclose(input.release())&&crc==entry.crc,"ZIP checksum mismatch "+p.string());
    if(entry.size==-2) {
        Path link(target);
        require(!link.is_absolute()&&target.find('\0')==string::npos,"invalid Steam symlink");
        relative((p.parent_path()/link).lexically_normal().string());
        fs::create_symlink(link,dest);
    } else {
        out.close();
        require(total==entry.size,"truncated "+p.string());
        fs::permissions(dest,fs::perms(entry.mode));
    }
}
static string receipt(const Tree& files) {
    ostringstream listing;
    for(const auto& [path,entry]:files)
        listing<<path.string()<<(entry.size==-1?"/":"")<<','<<entry.size<<';'<<entry.stamp<<';'<<entry.crc<<'\n';
    listing<<"OSVER=-183\nVERSION=3\n";
    // Steam's local installation record uses SHA-1 for format compatibility.
    // The public package downloads are independently pinned with SHA-256.
    auto body=listing.str();
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned length=0;
    require(EVP_Digest(body.data(),body.size(),digest,&length,EVP_sha1(),nullptr)==1&&length==20,
            "failed to write Steam installation record");
    listing<<"SHA1="<<hex<<uppercase<<setfill('0');
    for(unsigned i=0;i<length;++i)listing<<setw(2)<<unsigned(digest[i]);
    return listing.str()+"\n";
}
static void tree_check(Path root) {
    for(auto name:{"steam.sh","steamrt64/steam","steamrt64/steamwebhelper"}) {
        auto file=root/name;
        require(fs::is_regular_file(fs::symlink_status(file))&&fs::file_size(file)&&
                !access(file.c_str(),X_OK),"missing executable "+file.string());
    }
    for(string channel:{"","steamdeck_stable_"}) {
        auto base="steam_client_"+channel+"steamrt64";
        verify(root/"package"/(base+".manifest"),pin);
        verify(root/"package"/(base+".installed"),
               "840d52d3fe2ab4db10eea6995558a41267925f323ad826b54f0f4c6fc2442b5d");
    }
}
static void check_owner(const Path& path,uid_t owner) {
    struct stat st{};
    require(!lstat(path.c_str(),&st)&&st.st_uid==owner,"wrong Steam owner "+path.string());
    if(S_ISDIR(st.st_mode))
        require((st.st_mode&0700)==0700,"inaccessible Steam directory "+path.string());
}
static void readback(Path root,const Tree& files,uid_t owner=geteuid()) {
    check_owner(root,owner);
    tree_check(root);
    set<Path> expected={"package"};
    for(string channel:{"","steamdeck_stable_"})
        for(string ext:{"manifest","installed"})
            expected.insert("package/steam_client_"+channel+"steamrt64."+ext);
    for(const auto& [path,entry]:files) {
        for(auto p=path;!p.empty();p=p.parent_path())expected.insert(p);
        auto file=root/path;
        struct stat st{};
        require(!lstat(file.c_str(),&st)&&st.st_mtime==entry.stamp,"missing or changed "+path.string());
        if(entry.size==-1) {
            require(S_ISDIR(st.st_mode),"not a Steam directory "+path.string());
            continue;
        }
        auto crc=crc32(0,Z_NULL,0);
        if(entry.size==-2) {
            require(S_ISLNK(st.st_mode),"not a Steam link "+path.string());
            auto link=fs::read_symlink(file).string();
            crc=crc32(crc,reinterpret_cast<const Bytef*>(link.data()),link.size());
        } else {
            require(S_ISREG(st.st_mode)&&st.st_nlink==1&&st.st_size==entry.size&&
                    (st.st_mode&0777)==entry.mode,"unexpected Steam file "+path.string());
            ifstream input(file,ios::binary);
            array<char,65536> buf;
            while(input.read(buf.data(),buf.size())||input.gcount())
                crc=crc32(crc,reinterpret_cast<Bytef*>(buf.data()),input.gcount());
            require(input.eof()&&!input.bad(),"cannot read "+path.string());
        }
        require(crc==entry.crc,"changed Steam data "+path.string());
    }
    for(auto& item:fs::recursive_directory_iterator(root)) {
        check_owner(item.path(),owner);
        require(expected.erase(item.path().lexically_relative(root))==1,"extra Steam file "+item.path().string());
    }
    require(expected.empty(),"incomplete Steam tree");
    cout<<"Steam verified "<<files.size()<<" archive entries"<<endl;
}
static Tree prepare(Path cache,Path dest) {
    require(!fs::exists(fs::symlink_status(dest)),"existing Steam destination");
    auto files=inventory(cache);
    plan(files,dest.parent_path());
    auto stage=dest.string()+".partial";
    require(fs::create_directory(stage),"new Steam staging directory required");
    try {
        for(const auto& pkg:packages()) {
            auto z=open_zip(cache/pkg.asset.name);
            for(const auto& [path,entry]:files)
                if(entry.archive==pkg.asset.name)extract(z.get(),stage,path,entry);
        }
        auto installed=receipt(files);
        auto package=Path(stage)/"package";
        require(!fs::is_symlink(package),"invalid Steam package directory");
        fs::create_directories(package);
        for(string channel:{"","steamdeck_stable_"}) {
            auto base="steam_client_"+channel+"steamrt64";
            fs::copy_file(manifest,package/(base+".manifest"));
            auto record=package/(base+".installed");
            require(!fs::exists(fs::symlink_status(record)),"preexisting Steam receipt");
            write_text(record,installed);
        }
        for(auto it=files.rbegin();it!=files.rend();++it) {
            const auto& [path,entry]=*it;
            timespec time[2]={{entry.stamp,0},{entry.stamp,0}};
            require(!utimensat(AT_FDCWD,(Path(stage)/path).c_str(),time,AT_SYMLINK_NOFOLLOW),
                    "cannot set timestamp "+path.string());
        }
        readback(stage,files);
        require(!renameat2(AT_FDCWD,stage.c_str(),AT_FDCWD,dest.c_str(),RENAME_NOREPLACE),
                "cannot publish Steam client without replacing existing data");
    } catch(...) {
        fs::remove_all(stage);
        throw;
    }
    return files;
}
} // namespace steam_cache
