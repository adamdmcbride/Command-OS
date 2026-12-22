// Release checks for the two pinned, public kernels. Nothing is loaded into
// the builder's kernel. Always supply both the target root and kernel release.
#include <algorithm>
#include <cctype>
#include <sstream>
static string intel_release(Path kernel) {
    // Linux x86 boot protocol, kernel_version is relative to the second sector.
    ifstream in(kernel,ios::binary);
    char header[528];
    require(in.read(header,sizeof header) && string(header+514,4)=="HdrS","invalid Intel boot header");
    auto u=[&](int i){return static_cast<unsigned char>(header[i]);};
    unsigned offset=u(526)+256u*u(527);
    require(offset>=16,"missing Intel kernel version");
    in.seekg(512+offset);
    string version;
    char c;
    while(in.get(c) && c!=' ' && c!='\0') {
        require(version.size()<64 && (isalnum(static_cast<unsigned char>(c)) ||
                c=='-'||c=='_'||c=='.'||c=='+'),"bad Intel kernel version");
        version+=c;
    }
    require(in && !version.empty() && isdigit(static_cast<unsigned char>(version.front())),
            "unreadable Intel kernel release");
    return version;
}

static vector<string> preload(Path root,string name) {
    // systemd uses the first file of the same name in priority order.
    for(string dir:{"etc","run","usr/local/lib","usr/lib"}) {
        auto file=root/dir/"modules-load.d"/name;
        auto status=fs::symlink_status(file);
        if(!fs::exists(status))continue;
        if(fs::is_symlink(status)&&fs::read_symlink(file)=="/dev/null")return {};
        require(fs::is_regular_file(status),"unexpected preload "+file.string());
        istringstream lines(read_text(file));
        string line;
        vector<string> modules;
        while(getline(lines,line)) {
            istringstream row(line);
            string module,rest;
            if(!(row>>module) || module[0]=='#'||module[0]==';')continue;
            require(!(row>>rest),"malformed "+file.string());
            for(auto& c:module) if(c=='-')c='_';
            modules.push_back(module);
        }
        return modules;
    }
    return {};
}

static void pi_ntsync(Path root) {
    // Frame ships ntsync.conf. The pinned Pi OS donor has no such module.
    // Refuse a changed donor or a shared configuration instead of masking it.
    auto config=read_text(root/"usr/share/doc/command-os-pi5/kernel.config");
    require(config.find("\n# CONFIG_NTSYNC is not set\n")!=string::npos &&
            config.find("\nCONFIG_NTSYNC=")==string::npos,"review changed Pi NTsync support");
    auto mask=root/"etc/modules-load.d/ntsync.conf";
    require(!fs::exists(fs::symlink_status(mask)) && preload(root,"ntsync.conf")==vector<string>{"ntsync"},
            "review changed Frame NTsync preload");
    link_to("/dev/null",mask);
}
static void module_release(string release,string module,string identity,string metadata) {
    require(identity==module+"\n","wrong module identity for "+module);
    istringstream info(metadata);
    string version;
    require((info>>version)&&version==release,"missing or mismatched "+module+" module for "+release);
}
static void check_kernel(bool pi,Path root,Path out) {
    // prepare_layer already checks the Pi boot image banner against this pin.
    const string release=pi?"6.18.65+rpt-rpi-v8":intel_release(out/"esp/EFI/Command/linux");
    require(fs::read_symlink(root/"lib")=="usr/lib" &&
            fs::is_regular_file(root/"usr/lib/modules"/release/"modules.dep.bin"),
            "missing module index for "+release);
    auto hid=preload(root,"hid-preload.conf");
    for(string driver:{"hid_nintendo","hid_playstation"})
        require(find(hid.begin(),hid.end(),driver)!=hid.end(),"missing controller preload "+driver);
    require(preload(root,"ntsync.conf")==(pi?vector<string>{}:vector<string>{"ntsync"}),
            "unexpected NTsync preload for "+release);
    vector<string> modules={"uinput","hid_steam","hid_nintendo","hid_playstation"};
    if(pi)modules.insert(modules.end(),{"v3d","vc4","brcmfmac"});
    else modules.insert(modules.end(),{"ntsync","i915","nvme","applesmc","hid_apple","snd_hda_intel"});
    auto evidence=out/"module-versions";
    require(fs::create_directory(evidence),"new module evidence directory required");
    for(auto& name:modules) {
        run({"modinfo","-b",root,"-k",release,"-F","name",name},evidence/(name+".name"));
        run({"modinfo","-b",root,"-k",release,"-F","vermagic",name},evidence/name);
        module_release(release,name,read_text(evidence/(name+".name")),read_text(evidence/name));
    }
    cout<<"verified "<<modules.size()<<" modules for "<<release<<endl;
}
