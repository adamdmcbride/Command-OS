// SPDX-License-Identifier: MIT
// Read-only V3D GET_PARAM comparison. Self-test never opens a device.
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include "r28_userptr.h"

namespace {
struct Query { uint32_t id; const char *name; };
constexpr Query queries[]{
    {DRM_V3D_PARAM_GLOBAL_RESET_COUNTER,"global_before"},
    {DRM_V3D_PARAM_CONTEXT_RESET_COUNTER,"context_before"},
    {DRM_V3D_PARAM_SUPPORTS_TFU,"tfu"},
    {DRM_V3D_PARAM_SUPPORTS_CSD,"csd"},
    {DRM_V3D_PARAM_SUPPORTS_CACHE_FLUSH,"flush"},
    {DRM_V3D_PARAM_SUPPORTS_PERFMON,"perfmon"},
    {DRM_V3D_PARAM_SUPPORTS_MULTISYNC_EXT,"multisync"},
    {DRM_V3D_PARAM_SUPPORTS_CPU_QUEUE,"cpu_queue"},
    {DRM_V3D_PARAM_SUPPORTS_TFU_CCOL,"tfu_ccol"},
    {DRM_V3D_PARAM_MAX_PERF_COUNTERS,"counters"},
    {DRM_V3D_PARAM_SUPPORTS_SUPER_PAGES,"superpages"},
    {DRM_V3D_PARAM_PRIORITY_MASK,"priority_mask"},
    {DRM_V3D_PARAM_SUPPORTS_USERPTR,"userptr"},
    {DRM_V3D_PARAM_CONTEXT_RESET_COUNTER,"context_after"},
    {DRM_V3D_PARAM_GLOBAL_RESET_COUNTER,"global_after"}
};
static_assert(DRM_V3D_PARAM_SUPPORTS_USERPTR==256 && DRM_V3D_PARAM_PRIORITY_MASK==4096);
struct Value { int error; uint64_t value; };
using Report = std::array<Value,std::size(queries)>;
bool accept(const Report &rows,bool enabled) {
    for(size_t i=0;i<rows.size();++i) {
        const auto &row=rows[i];
        const auto id=queries[i].id;
        if(id==DRM_V3D_PARAM_SUPPORTS_USERPTR && !enabled){
            if(row.error!=EINVAL || row.value) return false;
            continue;
        }
        if(row.error) return false;
        switch(id) {
        case DRM_V3D_PARAM_CONTEXT_RESET_COUNTER:
        case DRM_V3D_PARAM_GLOBAL_RESET_COUNTER: if(row.value) return false; break;
        case DRM_V3D_PARAM_MAX_PERF_COUNTERS: if(!row.value || row.value>UINT32_MAX) return false; break;
        case DRM_V3D_PARAM_SUPPORTS_SUPER_PAGES: if(row.value>1) return false; break;
        case DRM_V3D_PARAM_PRIORITY_MASK: if(row.value!=3 && row.value!=7) return false; break;
        default: if(row.value!=1) return false;
        }
    }
    return true;
}
int selftest() {
    unsigned rejected=0;
    for(bool enabled:{false,true}){
        Report r{};
        for(size_t i=2;i<=8;i++)r[i]={0,1};
        r[9]={0,32}; r[10]={0,1}; r[11]={0,3};
        r[12]=enabled ? Value{0,1} : Value{EINVAL,0};
        if(!accept(r,enabled) || accept(r,!enabled))return 2;
        r[10]={0,0};r[11]={0,7};
        if(!accept(r,enabled))return 2;
        for(size_t i=0;i<r.size();i++){
            for(Value invalid: {Value{EIO,0},Value{0,UINT64_MAX}}){
                auto bad=r;bad[i]=invalid;
                if(accept(bad,enabled))return 2;
                ++rejected;
            }
        }
    }
    std::printf("CAPS_SELFTEST modes=2 rejected=%u device=0\n",rejected);
    return rejected==60?0:2;
}
}
int main(int argc,char **argv){
    if(argc!=2)return 2;
    if(!std::strcmp(argv[1],"selftest"))return selftest();
    const bool enabled=!std::strcmp(argv[1],"userptr");
    if(!enabled && std::strcmp(argv[1],"plain"))return 2;
    const int fd=open("/dev/dri/renderD128",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    struct stat st{};
    char name[32]{};
    drm_version version{};
    version.name=name;version.name_len=sizeof(name)-1;
    if(fd<0 || fstat(fd,&st) || !S_ISCHR(st.st_mode) || major(st.st_rdev)!=226 ||
       minor(st.st_rdev)!=128 || ioctl(fd,DRM_IOCTL_VERSION,&version)!=0 ||
       version.name_len!=3 || std::strcmp(name,"v3d"))return 3;
    Report rows{};
    for(size_t i=0;i<rows.size();i++){
        drm_v3d_get_param p{};
        p.param=queries[i].id;
        const int rc=ioctl(fd,DRM_IOCTL_V3D_GET_PARAM,&p);
        rows[i]={rc<0 ? errno : (rc ? EIO:0),p.value};
        std::printf("PARAM id=%u key=%s errno=%d value=%llu\n",queries[i].id,
                    queries[i].name,rows[i].error,static_cast<unsigned long long>(p.value));
    }
    if(close(fd) || !accept(rows,enabled))return 4;
    std::printf("CAPS_EXPECTED mode=%s rows=%zu submitted=0\n",argv[1],rows.size());
}
