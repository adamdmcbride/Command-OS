// SPDX-License-Identifier: MIT
// Exact extracted loader branches with modeled providers. Never opens a display.
#include "command_window.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>
#ifdef NDEBUG
#error assertions are part of this test
#endif

namespace {
using List = std::vector<uint64_t>;
constexpr uint64_t uif = DRM_FORMAT_MOD_BROADCOM_UIF;
constexpr uint64_t linear = DRM_FORMAT_MOD_LINEAR;
static_assert(uif == 0x0700000000000006ull && linear == 0);
enum { LOADER_DRI3_DRAWABLE_WINDOW = 1, __DRI_IMAGE_USE_SHARE = 1,
       __DRI_IMAGE_USE_SCANOUT = 2, __DRI_IMAGE_USE_BACKBUFFER = 4,
       __DRI_IMAGE_USE_PROTECTED = 8, __DRI_IMAGE_ATTRIB_NUM_PLANES = 10,
       __DRI_IMAGE_ATTRIB_MODIFIER_UPPER, __DRI_IMAGE_ATTRIB_MODIFIER_LOWER };
struct pipe_screen {
    bool resource_create_with_modifiers;
    const char *(*get_name)(pipe_screen *);
};
struct Screen { struct { pipe_screen *screen; } base; };
struct dri_image {
    bool explicit_layout;
    int queries[3]{};
};
struct Buffer { int cpp = 4; dri_image *image = nullptr; uint64_t modifier = 0; };
struct loader_dri3_drawable {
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
struct Choice { unsigned flags; List mods; };
enum class Fault {
    none, null_image, no_planes, zero_planes, two_planes, no_upper, no_lower,
    wrong_upper, wrong_lower, implicit, substituted_linear, capability_error,
    capability_shrank, capability_grew, first_probe_error, no_reply, end
};
struct Case {
    List window, screen, gpu;
    std::vector<Choice> calls;
    Fault fault{};
    bool scanout_fails{};
    unsigned probes{}, destroyed{}, live{}, replies{}, allocated{};
} ctx;
int xcb_dri3_get_supported_modifiers(int,int,int,int bpp) { assert(bpp == 32); return 1; }
Reply *xcb_dri3_get_supported_modifiers_reply(int,int,xcb_generic_error_t **) {
    if (ctx.fault == Fault::no_reply) return nullptr;
    ++ctx.replies;
    return new Reply{uint32_t(ctx.window.size()),uint32_t(ctx.screen.size())};
}
auto xcb_dri3_get_supported_modifiers_window_modifiers(Reply *) { return ctx.window.data(); }
auto xcb_dri3_get_supported_modifiers_screen_modifiers(Reply *) { return ctx.screen.data(); }
bool dri_query_dma_buf_modifiers(Screen *, unsigned, int cap, uint64_t *p, unsigned *, int *n) {
    if (!cap) {
        ++ctx.probes;
        *n = int(ctx.gpu.size());
        return true;
    }
    assert(cap == int(ctx.gpu.size()) && p);
    std::copy(ctx.gpu.begin(), ctx.gpu.end(), p);
    *n = cap;
    // Even a plausible nonempty array must be ignored if its call failed.
    if (ctx.probes == 1 && ctx.fault == Fault::first_probe_error) return false;
    if (ctx.probes == 2) {
        if (ctx.fault == Fault::capability_error) return false;
        if (ctx.fault == Fault::capability_shrank) *n = 0;
        if (ctx.fault == Fault::capability_grew) *n = cap + 1;
    }
    return true;
}
dri_image *dri_create_image(Screen *,int,int,int,const uint64_t *p,unsigned n,
                            unsigned flags,Buffer *) {
    assert(!ctx.live && ((p == nullptr) == (n == 0)));
    ctx.calls.push_back({flags, n ? List(p,p+n) : List{}});
    const bool tiled = !(flags & __DRI_IMAGE_USE_SCANOUT);
    if (tiled ? ctx.fault == Fault::null_image : ctx.scanout_fails) return nullptr;
    ++ctx.live;
    return new dri_image{tiled};
}
bool dri2_query_image(dri_image *image,int attr,int *out) {
    const Fault f = image->explicit_layout ? ctx.fault : Fault::none;
    int k = attr - __DRI_IMAGE_ATTRIB_NUM_PLANES;
    assert(k >= 0 && k < 3 && ++image->queries[k] == 1);
    if (k == 0) {
        if (f == Fault::no_planes) return false;
        *out = f == Fault::zero_planes ? 0 : f == Fault::two_planes ? 2 : 1;
        return true;
    }
    if ((k == 1 && f == Fault::no_upper) || (k == 2 && f == Fault::no_lower))
        return false;
    uint64_t mod = image->explicit_layout ? uif : linear;
    if (f == Fault::implicit) mod = DRM_FORMAT_MOD_INVALID;
    if (f == Fault::substituted_linear) mod = linear;
    if (f == Fault::wrong_upper) mod ^= uint64_t(1) << 32;
    if (f == Fault::wrong_lower) mod ^= 1;
    *out = int(uint32_t(mod >> (k == 1 ? 32 : 0)));
    return true;
}
void dri2_destroy_image(dri_image *image) {
    assert(ctx.live == 1);
    --ctx.live;
    ++ctx.destroyed;
    delete image;
}
void release(Reply *r) { assert(ctx.replies == 1); --ctx.replies; delete r; }
void release(uint64_t *p) { if (p) { assert(ctx.allocated); --ctx.allocated; } delete[] p; }
uint64_t *allocate(size_t size) { ++ctx.allocated; return new uint64_t[size / sizeof(uint64_t)]; }
#define malloc(n) allocate(n)
#define free(p) release(p)
static bool
#include "modcheck.inc"
int run(loader_dri3_drawable *draw, bool back_buffer, unsigned fourcc, int depth) {
    Buffer data, *buffer = &data;
    int width=1920, height=1080, format=1, num_planes=0;
    uint32_t count=0;
    uint64_t *modifiers=nullptr;
    bool explicit_uif=false;
    dri_image *pixmap_buffer=nullptr;
#include "same-screen.inc"
    }
    if (!buffer->image) return 0;
    pixmap_buffer = buffer->image;
#include "planes.inc"
#include "modifier.inc"
    assert(num_planes == 1);
    assert(explicit_uif == pixmap_buffer->explicit_layout);
    assert(buffer->modifier == (explicit_uif ? uif : linear));
    for (int count : pixmap_buffer->queries) assert(count == 1);
    dri2_destroy_image(buffer->image);
    return explicit_uif ? 2 : 1;
no_image:
    return -1;
}
#undef malloc
#undef free
}

int main() {
    unsigned cases=0, accepted=0, retries=0, failed=0, rejected_caps=0, no_reply=0;
    const List windows[]={{}, {linear}, {linear,uif}, {uif}, {uif,linear,uif}};
    for (auto &window : windows)
    for (bool support : {false,true})
    for (unsigned bits=0;bits<128;++bits)
    for (int k=0;k<int(Fault::end);++k) {
        ctx=Case{};
        ctx.fault=Fault(k);
        ctx.window=window;
        ctx.screen={linear,uif};
        ctx.gpu=support ? List{linear,uif} : List{linear};
        ctx.scanout_fails=bits&1;
        bool win=bits&2, priv=bits&4, back=bits&8, caps=bits&16, multi=bits&32, v3d=bits&64;
        pipe_screen ps{caps,v3d ? +[](pipe_screen*){return "V3D 7.1.10.2";} : nullptr};
        Screen screen{{&ps}};
        loader_dri3_drawable draw{&screen,&screen,multi,priv,int(win)};
        const int result=run(&draw,back,DRM_FORMAT_ARGB8888,24);
        assert(!ctx.live && !ctx.allocated && !ctx.replies);
        ++cases;
        if (caps && multi && ctx.fault==Fault::no_reply) {
            assert(ctx.calls.empty() && result==-1); ++no_reply; continue;
        }
        bool eligible=multi && caps && v3d && win && back && !priv && support &&
                      std::find(window.begin(),window.end(),uif)!=window.end();
        bool capfail=ctx.fault>=Fault::capability_error && ctx.fault<=Fault::first_probe_error;
        bool attempt=eligible && !capfail;
        if(eligible && capfail) ++rejected_caps;
        if (attempt) {
            assert(!ctx.calls.empty() && ctx.calls.front().flags==5 && ctx.calls.front().mods==List{uif});
            if (ctx.fault==Fault::none) {
                assert(ctx.calls.size()==1 && ctx.destroyed==1 && result==2);
                ++accepted;
                continue;
            }
            ++retries;
        }
        assert(ctx.calls.size()==1+unsigned(attempt));
        const auto &last=ctx.calls.back();
        const bool usable=!window.empty() && !(window==List{uif} && !support) &&
                          ctx.fault!=Fault::first_probe_error;
        assert(last.mods==(multi && caps ? (usable ? window : ctx.screen) : List{}));
        assert(last.flags==(priv ? 15u : 7u));
        assert(result==int(!ctx.scanout_fails));
        assert(ctx.destroyed==unsigned(attempt && ctx.fault!=Fault::null_image)+unsigned(result));
        failed+=attempt && !result;
    }
    assert(cases==20480 && accepted==6 && retries==60 && failed==30 &&
           rejected_caps==24 && no_reply==320);
    std::printf("TILE_PASS cases=%u accepted=%u retries=%u both_failed=%u cap_reject=%u no_reply=%u\n",
                cases,accepted,retries,failed,rejected_caps,no_reply);
    return 0;
}
