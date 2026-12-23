// SPDX-License-Identifier: MIT
// Compile the pinned Mesa functions against a deterministic sync-file model.
// A bit denotes one unfinished producer. Sync files snapshot the current mask.
#ifdef NDEBUG
#error "The test requires assertions"
#endif
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <utility>
#include <array>
#include <initializer_list>
using Mask = unsigned;
static constexpr Mask local = 1, first = 2, second = 4, job = 8;
using Point = std::pair<uint32_t, uint64_t>;
static std::map<Point, Mask> objects;
static std::map<int, Mask> files;
enum class Fault { none, exportLocal, merge, importWait, transfer, publish, importSignal, allocate };
static Fault fault;
static int errors, forced, flushes, nextfd;
static bool submit;
static constexpr uint32_t out = 1, scratch = 2, input = 3, dest = 4, temp = 5;
static int open_file(Mask m) {
    int f = nextfd++;
    assert(files.emplace(f, m).second);
    return f;
}
static int drop_file(int fd) { assert(files.erase(fd) == 1); return 0; }
static int sync_merge(const char *, int a, int b) {
    if (fault == Fault::merge) return -1;
    return open_file(files.at(a) | files.at(b));
}
static int sync_accumulate(const char *s, int *slot, int f) {
    int replacement = *slot < 0 ? open_file(files.at(f)) : sync_merge(s,*slot,f);
    if (replacement < 0) return -1;
    if (*slot >= 0) drop_file(*slot);
    *slot = replacement;
    return 0;
}
static int drmSyncobjExportSyncFile(int, uint32_t src, int *fd) {
    if ((src == out && fault == Fault::exportLocal) ||
        (src == scratch && fault == Fault::publish)) return -1;
    *fd = open_file(objects.at({src,0}));
    return 0;
}
static int drmSyncobjImportSyncFile(int, uint32_t dst, int f) {
    if ((dst == scratch && fault == Fault::importWait) ||
        (dst == dest && fault == Fault::importSignal)) return -1;
    objects[{dst,0}] = files.at(f);
    return 0;
}
static int drmSyncobjTransfer(int, uint32_t dst, uint64_t dp,
                              uint32_t src, uint64_t sp, int) {
    if (dst == dest && fault == Fault::transfer) return -1;
    objects[{dst,dp}] = objects.at({src,sp});
    return 0;
}
[[maybe_unused]] static int drmSyncobjTimelineSignal(int, uint32_t *dst, uint64_t *point, int) {
    ++forced;
    objects[{*dst,*point}] = 0;
    return 0;
}
static int drmSyncobjCreate(int, int, uint32_t *id) {
    *id=temp;
    assert(objects.emplace(Point{temp,0},0).second);
    return 0;
}
static int drmSyncobjDestroy(int, uint32_t id) {
    assert(objects.erase({id,0}) == 1);
    return 0;
}
static constexpr int DRM_SYNCOBJ_WAIT_FLAGS_WAIT_AVAILABLE=1;
static int drmSyncobjWait(int, uint32_t *id, int, int64_t, int flag, void *) {
    assert(flag==DRM_SYNCOBJ_WAIT_FLAGS_WAIT_AVAILABLE && objects.count({*id,0}));
    return 0;
}
struct pipe_fence_handle {};
struct v3d_fence : pipe_fence_handle { int fd=-1; uint32_t syncobj=0; };
struct pipe_screen {
    int ext_epoch=0;
    void fence_reference(pipe_screen *,pipe_fence_handle **f,void *) {
        if (*f) {
            auto *p=static_cast<v3d_fence*>(*f);
            if (p->fd>=0) drop_file(p->fd);
            delete p;
            *f=nullptr;
        }
    }
};
struct pipe_context { pipe_screen *screen; };
struct v3d_context : pipe_context {
    int fd=50, in_fence_fd=-1, yuv=0;
    uint32_t out_sync=out,in_syncobj=scratch;
};
struct v3d_pending { unsigned count=0; };
static v3d_fence *v3d_fence_create(v3d_context *, int f) {
    if (fault==Fault::allocate) return nullptr;
    auto *p=new v3d_fence;
    p->fd=f;
    return p;
}
static void v3d_external_epoch_bump(int *epoch) { ++*epoch; }
static void v3d_yuv_flush(pipe_context *, int *) {}
#define close drop_file
#define MESA_TRACE_FUNC() ((void)0)
#define mesa_loge(...) (++errors)
#include "pending.inc"
static void v3d_flush(pipe_context *ctx) {
    ++flushes;
    if (!submit) return;
    auto *v=static_cast<v3d_context*>(ctx);
    uint32_t wait=out;
    assert(v3d_input_sync(v->fd,v->in_fence_fd,scratch,&wait));
    objects[{out,0}]=objects.at({wait,0})|job;
    v3d_pending pending{1};
    v3d_sync_submitted(&pending,&v->in_fence_fd,true);
    assert(!pending.count && v->in_fence_fd==-1);
}
#define v3d_context(p) static_cast<v3d_context *>(p)
#include "server.inc"
#include "flush.inc"
#undef v3d_context
#undef close

enum Target { file, binary, timeline, exported };
static v3d_context start(pipe_screen &s) {
    objects.clear();
    assert(files.empty());
    nextfd=0; // Exercise valid descriptor zero, including merged waits.
    errors=forced=flushes=0;
    submit=false;
    fault=Fault::none;
    objects[{out,0}]=local;
    objects[{scratch,0}]=0;
    v3d_context v;
    v.screen=&s;
    return v;
}
static void enqueue(v3d_context &v,int kind,Mask dependency) {
    v3d_fence src;
    uint64_t point=kind==2?17:0;
    if (kind==0) src.fd=open_file(dependency);
    else { src.syncobj=input;objects[{input,point}]=dependency; }
    v3d_fence_server_sync(&v,&src,point);
    if (src.fd>=0) drop_file(src.fd);
    assert(v.in_fence_fd>=0 && !objects.count({temp,0}));
}
static Mask snapshot(v3d_context &v,Target target) {
    if (target==exported) {
        pipe_fence_handle *f=nullptr;
        v3d_pipe_flush(&v,&f,0);
        assert(f);
        Mask m=files.at(static_cast<v3d_fence*>(f)->fd);
        v.screen->fence_reference(v.screen,&f,nullptr);
        return m;
    }
    v3d_fence dst;
    if (target==file) dst.fd=open_file(0);
    else dst.syncobj=dest;
    uint64_t point=target==timeline?93:0;
    v3d_fence_server_signal(&v,&dst,point);
    if (target!=file) return objects.at({dest,point});
    Mask m=files.at(dst.fd);
    drop_file(dst.fd);
    return m;
}
static bool correct(Mask seen,Mask required) {
    // Test every subset of released producers, including both release orders.
    for (Mask done=0;done<16;done++)
        if (((seen&~done)==0)!=((required&~done)==0)) return false;
    return true;
}
static void finish(v3d_context &v) {
    if (v.in_fence_fd>=0) drop_file(v.in_fence_fd);
    assert(files.empty());
}
int main() {
    std::array<unsigned,4> misses{};
    unsigned cases=0, faults=0, badfault=0, snapshots=0;
    for (Target t:{file,binary,timeline,exported})
    for (int kind:{0,1,2}) for (int count:{0,1,2}) for (bool work:{false,true}) {
        pipe_screen s;
        auto v=start(s);
        Mask expected=local;
        if (count) { enqueue(v,kind,first); expected|=first; }
        if (count==2) { enqueue(v,(kind+1)%3,second); expected|=second; }
        int wait=v.in_fence_fd;
        submit=work;
        if (work) expected|=job;
        Mask seen=snapshot(v,t);
        assert(v.in_fence_fd==(work?-1:wait));
        assert(flushes==1 && !errors && !forced);
        if (!correct(seen,expected)) ++misses[t];
        ++cases;
        finish(v);
    }
    for (Target t:{file,binary,timeline,exported}) {
        pipe_screen s;
        auto v=start(s);
        enqueue(v,0,first);
        Mask a=snapshot(v,t);
        enqueue(v,2,second);
        Mask b=snapshot(v,t);
        assert(files.size()==1 && files.at(v.in_fence_fd)==(first|second));
        submit=true;
        Mask c=snapshot(v,t);
        assert(v.in_fence_fd==-1 && files.empty());
        if (correct(a,3) && correct(b,7) && correct(c,15)) ++snapshots;
        finish(v);
    }
    for (Target t:{file,binary,timeline,exported})
    for (Fault f:{Fault::exportLocal,Fault::merge,Fault::importWait,Fault::transfer,
                 Fault::publish,Fault::importSignal,Fault::allocate}) {
        if ((f==Fault::transfer && t!=timeline) || (f==Fault::publish && t==timeline) ||
            (f==Fault::importSignal && t!=binary) || (f==Fault::allocate && t!=exported)) continue;
        pipe_screen s;
        auto v=start(s);
        enqueue(v,0,first);
        const int saved=v.in_fence_fd;
        fault=f;
        bool changed=false;
        if (t==exported) {
            auto *old=new v3d_fence;
            const int oldfd=open_file(0);
            old->fd=oldfd;
            pipe_fence_handle *p=old;
            v3d_pipe_flush(&v,&p,0);
            changed=p!=nullptr;
            if (files.count(oldfd)) { changed=true; drop_file(oldfd); delete old; }
            s.fence_reference(&s,&p,nullptr);
        } else {
            v3d_fence dst;
            if (t==file) dst.fd=open_file(second);
            else dst.syncobj=dest;
            uint64_t pt=t==timeline?93:0;
            objects[{dest,pt}]=second;
            v3d_fence_server_signal(&v,&dst,pt);
            if (t==file) {changed=files.at(dst.fd)!=second;drop_file(dst.fd);}
            else changed=objects.at({dest,pt})!=second;
        }
        assert(saved==v.in_fence_fd && files.at(saved)==first);
        if (changed || forced || errors!=1 || files.size()!=1) ++badfault;
        ++faults;
        // Account for the old implementation leaking the replaced reference
        // or the exported FD on failure. Such cases already failed above.
        files.clear();v.in_fence_fd=-1;
        finish(v);
    }
    std::printf("cases=%u misses file=%u binary=%u timeline=%u flush=%u snapshots=%u/4 errors=%u/%u\n",
                cases,misses[0],misses[1],misses[2],misses[3],snapshots,badfault,faults);
    return misses[0] || misses[1] || misses[2] || misses[3] || snapshots!=4 || badfault;
}
