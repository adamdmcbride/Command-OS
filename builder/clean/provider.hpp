// Only called on an unbooted image owned by this build.
static string mesa_bundle_name(bool pi) {
    return pi?"command-mesa-pi5.tar.gz":"command-mesa-intel.tar.gz";
}
static string mesa_bundle_digest(bool pi) {
    return pi?"17fdcd3a6e5c3d9c2cec5a01534b80e7da1ac173cc72e5d4ea0f30b7dd26dd6a":
              "6731eae3644c860b5ed74a66b682805b63e5e9375463cc7e7b5b72e54f711629";
}
static bool pinned_mesa(bool pi,Path dir) {
    Path archive=dir/mesa_bundle_name(pi);
    if(fs::exists(fs::symlink_status(archive))) {
        verify(archive,mesa_bundle_digest(pi));
        return true;
    }
    require(!getenv("COMMAND_REQUIRE_MESA27"),"missing pinned "+archive.string());
    return false;
}
static void replace_constant(Path file,const string& old,const string& value) {
    auto data=read_text(file);
    auto pos=data.find(old);
    require(pos!=string::npos && data.find(old,pos+1)==string::npos && old.size()==value.size(),
            "unexpected layout in "+file.string());
    data.replace(pos,old.size(),value);
    write_text(file,data);
}
static void unpack_mesa(bool pi,Path dir,Path prefix) {
    auto archive=dir/mesa_bundle_name(pi);
    require(!fs::exists(fs::symlink_status(prefix/"lib")),"graphics already staged");
    verify(archive,mesa_bundle_digest(pi));
    fs::create_directories(prefix);
    run({"tar","--no-same-owner","-xf",archive,"-C",prefix});
    for(string part:{"lib","lib32"}) {
        if(pi && part=="lib32")continue;
        // The archived GBM front ends name build-time prefixes. Two Intel
        // widths cannot share a single default backend directory.
        string old=pi?"/opt/command-os/mesa-command/lib/gbm":"/opt/command-os/iris-combined/lib/gbm";
        auto dest="/opt/command-os/graphics/"+part+"/gbm";
        require(dest.size()<=old.size(),"GBM path too long");
        dest.resize(old.size(),'\0');
        replace_constant(prefix/part/"libgbm.so.1.0.0",'\0'+old+'\0','\0'+dest+'\0');
    }
    if(pi) {
        auto icd=prefix/"share/vulkan/icd.d/broadcom_icd.json";
        auto data=read_text(icd);
        string old="/opt/command-os/mesa-next-8bb810b789f5/lib/";
        auto pos=data.find(old);
        require(pos!=string::npos,"wrong V3DV prefix");
        data.erase(pos,old.size());
        write_text(icd,data);
    }
    write_text(prefix/"provider.sha256",mesa_bundle_digest(pi)+"  "+mesa_bundle_name(pi)+"\n");
}
static void system_mesa(bool pi,Path root) {
    const string base="/opt/command-os/graphics/lib";
    auto prefix=root/"opt/command-os/graphics";
    auto record=prefix/"share/vulkan/icd.d"/(pi?"broadcom_icd.json":"intel_hasvk_icd.json");
    auto manifest=read_text(record);
    auto library=pi?base+"/libvulkan_broadcom.so":"libvulkan_intel_hasvk.so"s;
    require(manifest.find("\""+library+"\"")!=string::npos,"incorrect system Vulkan driver");
    auto conf=root/"etc/ld.so.conf.d/00-command-mesa.conf";
    auto icd=root/"etc/vulkan/icd.d"/(pi?"command-broadcom.json":"command-hasvk.json");
    for(auto path:{conf,icd})
        require(!fs::exists(fs::symlink_status(path)),"conflicting provider "+path.string());
    // Original SteamOS libraries and non-target vendors stay available.
    // Put the Command copy first even on images with an earlier vendor cache.
    auto ld=root/"etc/ld.so.conf";
    require(read_text(ld).find("include /etc/ld.so.conf.d/*.conf")!=string::npos,
            "loader does not include ld.so.conf.d");
    write_text(conf,base+"\n"+(pi?"":base+"32\n"));
    write_text(icd,manifest);
    // Avoid registering the same physical GPU twice when the base includes
    // an absolute-path Broadcom or HasVK manifest. Preserve its exact bytes.
    for(auto sub:{"usr/share/vulkan/icd.d","etc/vulkan/icd.d"}) {
        auto path=root/sub;
        if(!fs::is_directory(path))continue;
        vector<Path> old;
        for(auto& entry:fs::directory_iterator(path)) {
            auto f=entry.path();
            if(f==icd || f.extension()!=".json")continue;
            require(fs::is_regular_file(fs::symlink_status(f)),"unexpected vendor record");
            if(read_text(f).find(pi?"libvulkan_broadcom.so":"libvulkan_intel_hasvk.so")!=string::npos)
                old.push_back(f);
        }
        for(auto& file:old){
            auto to=prefix/"original"/sub/file.filename();
            fs::create_directories(to.parent_path());
            require(!fs::exists(fs::symlink_status(to)),"duplicate original vendor record");
            fs::rename(file,to);
        }
    }
}
