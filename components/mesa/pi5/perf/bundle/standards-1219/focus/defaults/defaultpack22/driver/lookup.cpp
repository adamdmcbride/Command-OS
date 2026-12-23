// SPDX-License-Identifier: MIT
// Loader contracts only. An address does not demonstrate behavior.
#include <dlfcn.h>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>
struct Api {
    const char *soname;
    size_t required;
    void *lib{};
    std::set<std::string> seen{};
    unsigned absent{};
};
int main(int argc, char **argv) {
    if(argc!=2) return 2;
    std::map<std::string,Api> apis = {
        {"gl",{"libGL.so.1",657}}, {"gles2",{"libEGL.so.1",358}},
        {"egl",{"libEGL.so.1",44}}, {"opencl",{"libOpenCL.so.1",115}},
        {"vulkan",{"libvulkan.so.1",234}}};
    for (auto &[name,api]:apis) {
        api.lib=dlopen(api.soname, RTLD_LOCAL|RTLD_NOW);
        if(!api.lib) {std::fprintf(stderr,"%s %s\n",name.c_str(),dlerror());return 3;}
    }
    using Query=void(*(*)(const char*))();
    const auto query=reinterpret_cast<Query>(dlsym(apis.at("egl").lib,"eglGetProcAddress"));
    if(!query) return 4;
    std::ifstream in(argv[1]);
    std::string name,key;
    while(in>>name>>key) {
        auto &api=apis.at(name);
        if(!api.seen.insert(key).second) return 5;
        if((name=="gl"||name=="gles2") ? query(key.c_str())==nullptr : dlsym(api.lib,key.c_str())==nullptr) {
            std::printf("ABSENT %s %s\n",name.c_str(),key.c_str());
            ++api.absent;
        }
    }
    if(!in.eof()) return 6;
    unsigned gaps=0;
    for(const auto &[scope,api]:apis) {
        if(api.seen.size()!=api.required) return 7;
        std::printf("LOOKUP %s resolved=%zu required=%zu\n",scope.c_str(),api.required-api.absent,api.required);
        gaps+=api.absent;
    }
    return gaps ? 8 : 0;
}
