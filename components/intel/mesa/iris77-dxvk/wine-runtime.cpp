// SPDX-License-Identifier: MIT
// Private Wine test runtime. Compare retained PE sections before accepting
// objcopy output. Inputs are WineHQ's unpacked, hash-pinned Windows modules.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <spawn.h>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <vector>

extern char **environ;
namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;

static void require(bool ok, const char *why) {
    if (!ok) throw std::runtime_error(why);
}

static Bytes read_file(const fs::path &name) {
    Bytes b(fs::file_size(name));
    std::ifstream in(name, std::ios::binary);
    in.read(reinterpret_cast<char *>(b.data()), b.size());
    require(in.good(), "read module");
    return b;
}

static uint32_t number(const Bytes &b, size_t at, size_t width = 4) {
    uint32_t result = 0;
    for (size_t i = 0; i < width; ++i)
        result |= uint32_t(b.at(at+i)) << (8*i);
    return result;
}

static Bytes range(const Bytes &b, size_t pos, size_t n) {
    require(pos <= b.size() && n <= b.size()-pos, "invalid section");
    return {b.begin()+pos,b.begin()+pos+n};
}

// Exclude only external debugging information. Include permissions, virtual
// addresses, unwind tables, imports, exports, resources and relocation data.
struct Image {
    Bytes header, directories;
    std::map<std::string, std::pair<Bytes,Bytes>> sections;
    std::map<std::string, size_t> padding;
    unsigned debug = 0;
    explicit Image(const Bytes &b) {
        const size_t pe = number(b, 60);
        require(number(b,0,2)==0x5a4d && number(b,pe)==0x4550, "PE header");
        const size_t o = pe+24, magic = number(b,o,2);
        require(magic==0x10b || magic==0x20b, "PE format");
        const size_t d = o+(magic==0x10b ? 96 : 112);
        require(number(b,d-4)==16 && number(b,d+32)==0 && number(b,d+36)==0, "certificate or directories");
        header = range(b,pe+4,2);
        for (size_t i=o+16; i<o+56; ++i) header.push_back(b.at(i));
        for (size_t i=o+68; i<d; ++i) header.push_back(b.at(i));
        directories = range(b,d,128);
        const size_t table = o+number(b,pe+20,2);
        const size_t strings = number(b,pe+12)+size_t(number(b,pe+16))*18;
        for (size_t i=0; i<number(b,pe+6,2); ++i) {
            size_t p=table+i*40;
            std::string name;
            for (size_t j=p;j<p+8 && b.at(j);++j) name+=char(b.at(j));
            if (!name.empty() && name[0]=='/') {
                const auto offset=std::stoul(name.substr(1));
                require(strings<b.size() && offset < b.size()-strings, "COFF string offset");
                name.clear();
                for (size_t j=strings+offset;b.at(j);++j) name+=char(b.at(j));
            }
            if (name.rfind(".debug_",0)==0 && (number(b,p+36)&0x02000000u)) {
                ++debug;
                continue;
            }
            auto meta=range(b,p+8,12);
            auto flags=range(b,p+36,4);
            meta.insert(meta.end(),flags.begin(),flags.end());
            auto content=range(b,number(b,p+20),number(b,p+16));
            const size_t used=number(b,p+8);
            if (used && used<content.size()) padding[name]=number(b,p+20)+used;
            require(sections.emplace(name,std::make_pair(std::move(meta),std::move(content))).second,"duplicate section");
        }
    }
    bool matches(const Image &other) const {
        return debug && !other.debug && directories==other.directories &&
            header==other.header && sections==other.sections;
    }
};

static bool trim(const fs::path &src, const fs::path &out) {
    const auto bytes=read_file(src);
    if (bytes.size()<64 || number(bytes,0,2)!=0x5a4d) return false;
    const auto address=size_t(number(bytes,60))+24;
    const auto directory=address+(number(bytes,address,2)==0x10b ? 96 : 112);
    if (number(bytes,directory+32) || number(bytes,directory+36)) return false;
    const Image original(bytes);
    if (!original.debug || !original.sections.count(".text")) return false;
    std::string args[]={"llvm-objcopy","--strip-debug",src.string(),out.string()};
    char *argv[]={args[0].data(),args[1].data(),args[2].data(),args[3].data(),nullptr};
    pid_t child;
    require(posix_spawnp(&child,argv[0],nullptr,nullptr,argv,environ)==0,"start objcopy");
    int status=0;
    require(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0,"objcopy failed");
    const auto smaller=read_file(out);
    const Image compact(smaller);
    // LLVM fills file-alignment padding with its own pattern. Preserve the
    // original trailing bytes outside VirtualSize before the full comparison.
    if (smaller.size()<bytes.size() && original.padding==compact.padding) {
        std::fstream f(out,std::ios::in|std::ios::out|std::ios::binary);
        for (const auto &[name,pos]:original.padding) {
            const auto &[meta,data]=original.sections.at(name);
            if (meta!=compact.sections.at(name).first) continue;
            size_t n=data.size()-number(meta,0);
            f.seekp(pos);
            f.write(reinterpret_cast<const char *>(bytes.data()+pos),n);
        }
        f.close();
        require(f.good(),"retain alignment padding");
    }
    if (smaller.size()>=bytes.size() || !original.matches(Image(read_file(out)))) {
        fs::remove(out);
        return false;
    }
    return true;
}

int main(int argc, char **argv) try {
    require(argc==3,"usage: wine-runtime INPUT_WINDOWS_DIR NEW_OUTPUT_DIR");
    const fs::path input=fs::absolute(argv[1]), output=fs::absolute(argv[2]);
    std::vector<fs::path> files;
    for (const auto &f : fs::directory_iterator(input)) {
        require(fs::is_regular_file(f.symlink_status()),"requires flat Wine directory");
        files.push_back(f.path());
    }
    std::sort(files.begin(),files.end());
    require(!files.empty() && fs::create_directory(output),"empty input or existing output");
    size_t changed=0, before=0, after=0;
    for (const auto &source:files) {
        const auto dest=output/source.filename();
        if (trim(source,dest)) ++changed;
        else fs::copy_file(source,dest);
        fs::permissions(dest,fs::status(source).permissions());
        before+=fs::file_size(source);
        after+=fs::file_size(dest);
    }
    std::cout<<"runtime="<<input.filename().string()<<" modules="<<files.size()<<" compact="<<changed
             <<" unchanged="<<files.size()-changed<<" before="<<before<<" after="<<after<<"\n";
    return 0;
} catch(const std::exception &error) {
    std::cerr<<"wine-runtime: "<<error.what()<<"\n";
    return 1;
}
