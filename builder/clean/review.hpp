// Export only the built Mesa client libraries. Never recurse into the image,
// which may also contain vendor ICDs and other third-party software.
static void review_drivers(bool pi,const Path& root,const Path& out) {
    auto stage=out/"graphics-review";
    require(fs::create_directory(stage),"existing graphics review");
    auto prefix=root/"opt/command-os/graphics";
    auto take=[&](const Path& name) {
        auto from=prefix/name;
        require(fs::is_regular_file(fs::symlink_status(from)) &&
                fs::canonical(from)==fs::canonical(prefix)/name,"unexpected graphics path "+name.string());
        install(from,stage/name);
        run({"cmp",from,stage/name});
    };
    for(string suffix:{"","32"}) {
        if(pi && !suffix.empty())continue;
        const Path lib="lib"+suffix;
        for(auto file:{"libEGL_mesa.so.0.0.0","libGLX_mesa.so.0.0.0","libgbm.so.1.0.0","gbm/dri_gbm.so",
                       "libgallium-27.0.0-devel.so","dri/libdril_dri.so",
                       pi?"libvulkan_broadcom.so":"libvulkan_intel_hasvk.so"})take(lib/file);
        auto alias=[&](Path name,Path dest) {
            require(fs::read_symlink(prefix/lib/name)==dest,"unexpected Mesa alias "+name.string());
            link_to(dest,stage/lib/name);
        };
        alias("libEGL_mesa.so.0","libEGL_mesa.so.0.0.0");
        alias("libGLX_mesa.so.0","libGLX_mesa.so.0.0.0");
        alias("libgbm.so.1","libgbm.so.1.0.0");
        alias(pi?"dri/v3d_dri.so":"dri/crocus_dri.so","libdril_dri.so");
        if(pi)alias("dri/vc4_dri.so","libdril_dri.so");
    }
    take("share/glvnd/egl_vendor.d/50_mesa.json");
    take(pi?"share/vulkan/icd.d/broadcom_icd.json":"share/vulkan/icd.d/intel_hasvk_icd.json");
    install("components/mesa/notices/Mesa-license.rst",stage/"Mesa-license.rst");
    if(pi)install("components/mesa/notices/Broadcom-source-notices.txt",stage/"Broadcom-source-notices.txt");
    install(out/"graphics.sha256",stage/"image-graphics.sha256");
    write_text(stage/"SOURCE",string(pi?"pi5-gallium 0f1b2cfe59d331d195dfe9578f6deac732884cd6\n"
              "pi5-v3dv 3838fc80365ef3fbf11329848f3d5e0a8b0e2c62\n":
              "intel-joint-v a8bfb406d19f1c2695c53086aa00f5a0c203dee3\n")+
              "SteamOS Expat compatibility enabled. Use a private mount namespace at /opt/command-os/graphics.\n");
    vector<string> files={"sha256sum"};
    for(auto& entry:fs::recursive_directory_iterator(stage))
        if(entry.is_regular_file())files.push_back(entry.path().lexically_relative(stage).string());
    sort(files.begin()+1,files.end());
    auto cwd=fs::current_path();
    fs::current_path(stage);
    try {run(files,stage/"SHA256SUMS");run({"sha256sum","-c","SHA256SUMS"});}
    catch(...) {fs::current_path(cwd);throw;}
    fs::current_path(cwd);
}
