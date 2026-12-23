// SPDX-License-Identifier: MIT
// Exercise the actual same-screen selection block with modeled XCB and DRI calls.
#include "command_window.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>

constexpr uint64_t uif = DRM_FORMAT_MOD_BROADCOM_UIF;
static_assert(uif == 0x0700000000000006ull);
enum { LOADER_DRI3_DRAWABLE_WINDOW = 1, __DRI_IMAGE_USE_SHARE = 1,
       __DRI_IMAGE_USE_SCANOUT = 2, __DRI_IMAGE_USE_BACKBUFFER = 4,
       __DRI_IMAGE_USE_PROTECTED = 8 };
using List = std::vector<uint64_t>;
struct pipe_screen {
    bool resource_create_with_modifiers;
    const char *(*get_name)(pipe_screen *);
};
struct Screen { struct { pipe_screen *screen; } base; };
struct Buffer { int cpp = 4; int image = 0; };
struct Draw {
    Screen *dri_screen_render_gpu, *dri_screen_display_gpu;
    bool multiplanes_available, is_protected_content;
    int type;
    int conn = 0, window = 0;
};
using xcb_dri3_get_supported_modifiers_cookie_t = int;
using xcb_generic_error_t = int;
struct xcb_dri3_get_supported_modifiers_reply_t {
    uint32_t num_window_modifiers, num_screen_modifiers;
};
using Reply = xcb_dri3_get_supported_modifiers_reply_t;
static List window, screen, supported;
struct Image { unsigned flags; List mods; };
static std::vector<Image> calls;
static bool fail_first;
int xcb_dri3_get_supported_modifiers(int,int,int,int bpp) { assert(bpp == 32);return 1; }
Reply *xcb_dri3_get_supported_modifiers_reply(int,int,xcb_generic_error_t **) {
    return new Reply{uint32_t(window.size()),uint32_t(screen.size())};
}
auto xcb_dri3_get_supported_modifiers_window_modifiers(Reply *) { return window.data(); }
auto xcb_dri3_get_supported_modifiers_screen_modifiers(Reply *) { return screen.data(); }
bool has_supported_modifier(Draw *, unsigned, const uint64_t *p, unsigned n) {
    for (unsigned i=0;i<n;i++)
        if (std::find(supported.begin(),supported.end(),p[i]) != supported.end()) return true;
    return false;
}
int dri_create_image(Screen *,int,int,int,const uint64_t *p,unsigned n,unsigned flags,Buffer *) {
    assert((p == nullptr) == (n == 0));
    calls.push_back({flags,n ? List(p,p+n) : List{}});
    return fail_first && calls.size()==1 ? 0 : 1;
}
void release(Reply *r) { delete r; }
void release(uint64_t *p) { delete[] p; }
int run(Draw *draw, bool back_buffer, int depth) {
    Buffer data, *buffer=&data;
    int width=1920,height=1080,format=1;
    uint32_t count=0,fourcc=DRM_FORMAT_ARGB8888;
    uint64_t *modifiers=nullptr;
#define malloc(n) new uint64_t[(n)/sizeof(uint64_t)]
#define free(p) release(p)
#include "same-screen.inc"
    }
#undef free
#undef malloc
    return buffer->image;
no_image:
    return -1;
}
int main() {
    unsigned cases=0, trials=0, retries=0;
    List sets[]={{},{0},{0,uif},{uif},{DRM_FORMAT_MOD_INVALID}};
    for (const auto &w: sets)
    for (const auto &s: sets)
    for (const auto &gpu: {List{0},List{0,uif}})
    for (int depth : {24, 32})
    for (unsigned bits=0;bits<256;bits++) {
        window=w;screen=s;supported=gpu;calls.clear();
        bool same=bits&1, multi=bits&2, caps=bits&4, priv=bits&8;
        bool win=bits&16, v3d=bits&32;
        fail_first=bits&64;
        pipe_screen ps{caps,v3d ? +[](pipe_screen*){return "V3D 7.1.10.2";} : nullptr};
        Screen a{{&ps}},b{{&ps}};
        Draw draw{&a,same ? &a : &b,multi,priv,int(win)};
        bool back=bits&128;
        int result=run(&draw,back,depth);
        ++cases;
        if (!same) { assert(calls.empty() && result==0); continue; }
        bool attempt=back && multi && caps && !priv && win && v3d &&
                     (w==sets[2] || w==sets[3]) && gpu.size()==2;
        trials+=attempt;
        retries+=attempt && fail_first;
        assert(calls.size()==1+unsigned(attempt && fail_first));
        if (attempt) {
            assert(calls.front().flags==5 && calls.front().mods==List{uif});
            assert(result==1);
            if (!fail_first) continue;
        } else assert(result==int(!fail_first));
        bool usable=w==sets[1] || w==sets[2] || (w==sets[3] && gpu.size()==2);
        auto expected=multi && caps ? (usable ? w : s) : List{};
        assert(calls.back().mods==expected && calls.back().flags==(priv ? 15u : 7u));
    }
    std::printf("cases %u attempts %u allocation retries %u\n",cases,trials,retries);
    return cases==25600 && trials==40 && retries==20 ? 0 : 1;
}
