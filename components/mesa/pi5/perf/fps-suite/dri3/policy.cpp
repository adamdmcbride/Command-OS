#include <cstdio>
#include <initializer_list>
#include "command_window.h"

int main() {
    constexpr uint64_t uif = DRM_FORMAT_MOD_BROADCOM_UIF;
    constexpr uint64_t linear = DRM_FORMAT_MOD_LINEAR;
    constexpr uint64_t invalid = DRM_FORMAT_MOD_INVALID;
    const char *names[] = {"V3D 7.1.10.2", "V3D 7.1.10.20", "other", nullptr};
    const uint64_t lists[][3] = {{invalid, linear, invalid}, {uif, linear, invalid},
                                {linear,uif,uif}, {linear,invalid,uif}};
    int checks = 0, eligible = 0;
    for (int ni = 0; ni < 4; ++ni)
    for (bool win : {true,false})
    for (bool priv : {true,false})
    for (auto fmt : {DRM_FORMAT_XRGB8888, DRM_FORMAT_ARGB8888, DRM_FORMAT_ABGR8888})
    for (int depth : {16,24,30,32})
    for (int cpp : {2,4})
    for (int index = 0; index < 5; ++index)
    for (int n = 0; n <= 3; ++n) {
        bool advertised = index > 0 && index <= n;
        bool correct = ni == 0 && win && !priv && cpp == 4 && advertised &&
            ((depth == 24 && fmt == DRM_FORMAT_XRGB8888) ||
             ((depth == 24 || depth == 32) && fmt == DRM_FORMAT_ARGB8888));
        auto got = command_window_uif(names[ni],win,priv,fmt,depth,cpp,
                                      index == 4 ? nullptr : lists[index],n);
        if (got != correct) return 1;
        ++checks;
        eligible += got;
    }
    std::printf("policy %d eligible %d\n",checks,eligible);
    return checks == 7680 && eligible == 18 ? 0 : 2;
}
