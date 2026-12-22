// Stage pinned driver bundles without a disk image or a GPU. Run unprivileged.
#define main builder_main
#include "main.cpp"
#undef main
int main(int argc,char** argv) try {
    require(argc==3,"usage: provider-test package-directory new-directory");
    Path dir=fs::absolute(argv[1]), out=fs::absolute(argv[2]);
    require(fs::create_directory(out),"new directory required");
    for(bool pi:{true,false}) {
        auto root=out/(pi?"pi5":"intel");
        auto prefix=root/"opt/command-os/graphics";
        require(pinned_mesa(pi,dir),"missing package");
        unpack_mesa(pi,dir,prefix);
        providers(pi,prefix);
        write_text(prefix/"env.sh",graphics_env(pi));
        write_text(root/"etc/ld.so.conf","include /etc/ld.so.conf.d/*.conf\n");
        auto old=root/"usr/share/vulkan/icd.d";
        write_text(old/"another.json","independent");
        write_text(old/"vendor.json",pi?"libvulkan_broadcom.so":"libvulkan_intel_hasvk.so");
        system_mesa(pi,root);
        require(!fs::exists(old/"vendor.json") && read_text(old/"another.json")=="independent" &&
                fs::is_regular_file(prefix/"original/usr/share/vulkan/icd.d/vendor.json"),"vendor conflict");
        auto base="/opt/command-os/graphics/lib"s;
        require(read_text(root/"etc/ld.so.conf.d/00-command-mesa.conf")==base+"\n"+(pi?"":base+"32\n"),
                "wrong loader configuration");
        for(string suffix:{"","32"}) {
            if(pi&&!suffix.empty())continue;
            auto path=base+suffix+"/gbm";
            require(read_text(root/(base+suffix).substr(1)/"libgbm.so.1").find(path+'\0')!=string::npos,
                    "wrong native GBM backend");
        }
        require(!fs::exists(prefix/"lib32")==pi,"unexpected multilib state");
        cout<<root<<" provider ready\n";
    }
    return 0;
} catch(const exception& e) {cerr<<e.what()<<'\n';return 1;}
