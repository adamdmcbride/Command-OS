// SPDX-License-Identifier: GPL-2.0
// CPU-only C++17 harness. No device, file descriptor or live kernel memory.
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;
constexpr unsigned PAGE_SHIFT = 12, PAGE_SIZE = 1u << PAGE_SHIFT;
constexpr unsigned V3D_CSD_CFG012_WG_COUNT_SHIFT = 16, DRM_V3D_MAX_PERF_COUNTERS = 32;
constexpr unsigned U32_MAX = UINT32_MAX;
constexpr int DMA_BIDIRECTIONAL = 1, PAGE_KERNEL = 2, VM_MAP = 3;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "check %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)
#define WARN_ON(c) CHECK(!(c))
#define likely(x) (x)
#define min_t(t,x,y) std::min<t>(x,y)
#define max(x,y) std::max(x,y)
#define drm_dbg(dev, ...) ((void)(dev))
#define check_add_overflow(x,y,z) __builtin_add_overflow(x,y,z)
#define DIV_ROUND_UP(x,y) (((x)+(y)-1)/(y))
#define CONFIG_COMMAND_PI_IO 1
enum Kind {
    V3D_CPU_JOB_TYPE_INDIRECT_CSD, V3D_CPU_JOB_TYPE_TIMESTAMP_QUERY,
    V3D_CPU_JOB_TYPE_RESET_TIMESTAMP_QUERY, V3D_CPU_JOB_TYPE_COPY_TIMESTAMP_QUERY,
    V3D_CPU_JOB_TYPE_COPY_PERFORMANCE_QUERY
};
struct dma_fence { int error = 0; };
struct Finish { dma_fence finished; };
static int dma_fence_get_status(dma_fence *f) { return f->error; }
static void dma_fence_set_error(dma_fence *f, int err) {
    CHECK(!f->error && err < 0);
    f->error = err;
}
static dma_fence *drm_syncobj_fence_get(dma_fence *f) { return f; }
static bool dma_fence_is_signaled(dma_fence *f) { return f && !f->error; }
static void dma_fence_put(dma_fence *) {}
static unsigned signals;
static void drm_syncobj_replace_fence(dma_fence *, dma_fence *) { ++signals; }
static u64 ktime_get_ns() { return 12345; }
struct drm_device { int dev; };
struct v3d_dev { drm_device drm; u32 ver, rev; };
struct Tracker {
    bool pinned = false, active = false, mapped = false, fail = false;
    int cpu = 0, device = 0, maps = 0, puts = 0, reads = 0, writes = 0;
    void check() const {
        CHECK(!active && !mapped && cpu == device && maps == puts + int(fail && maps));
    }
};
struct page { u8 *addr; Tracker *state; };
static size_t offset_in_page(size_t n) { return n % PAGE_SIZE; }
static void memcpy_from_page(char *buf, page *p, size_t pos, size_t n) {
    CHECK(p->state->active && pos + n <= PAGE_SIZE && n);
    ++p->state->reads;
    std::memcpy(buf, p->addr + pos, n);
}
static void memcpy_to_page(page *p, size_t pos, const char *buf, size_t n) {
    CHECK(p->state->active && pos + n <= PAGE_SIZE && n == 4);
    ++p->state->writes;
    std::memcpy(p->addr + pos, buf, n);
}
static void dma_sync_sgtable_for_cpu(int, Tracker *s, int dir) {
    CHECK(dir == DMA_BIDIRECTIONAL && !s->active && s->pinned);
    ++s->cpu;
    s->active = true;
}
static void dma_sync_sgtable_for_device(int, Tracker *s, int dir) {
    CHECK(dir == DMA_BIDIRECTIONAL && s->active && !s->mapped);
    ++s->device;
    s->active = false;
}
static int pgprot_writecombine(int) { return 0; }
static page *live[2];
static u8 *vmap(page **pp, size_t count, int flags, int prot) {
    auto &s = *pp[0]->state;
    CHECK(flags == VM_MAP && count == 2 && !s.mapped);
    CHECK(s.active == s.pinned && prot == (s.pinned ? PAGE_KERNEL : 0));
    ++s.maps;
    if (s.fail) return nullptr;
    CHECK(!live[1]);
    live[live[0] ? 1 : 0] = pp[0];
    s.mapped = true;
    return pp[0]->addr;
}
static void vunmap(u8 *ptr) {
    for (auto &p : live) {
        if (!p || p->addr != ptr) continue;
        CHECK(p->state->mapped);
        p->state->mapped = false;
        ++p->state->puts;
        p = nullptr;
        return;
    }
    CHECK(false);
}
struct drm_gem_shmem_object {
    struct { drm_device *dev; size_t size; } base;
    Tracker *sgt;
    page **pages;
};
struct v3d_bo {
    drm_gem_shmem_object base;
    bool userptr, read_only;
    u8 *vaddr;
};
static v3d_bo *to_v3d_bo(v3d_bo *bo) { return bo; }
using Bytes = std::array<u8, 2 * PAGE_SIZE>;
struct Buffer {
    alignas(8) Bytes data;
    Tracker t;
    page pages[2] = {{data.data(), &t}, {data.data() + PAGE_SIZE, &t}};
    page *ptrs[2] = {&pages[0], &pages[1]};
    v3d_bo bo;
    Buffer(v3d_dev &v, bool pinned) : bo{{{&v.drm, data.size()}, &t, ptrs}, pinned, false, nullptr} {
        t.pinned = pinned;
        data.fill(0x5a);
    }
};
struct v3d_job {
    struct { Finish *s_fence; } base;
    v3d_dev *v3d;
    v3d_bo *bo[2];
    unsigned bo_count;
    dma_fence *done_fence, *prev_fence, *dep_fences[1];
    int dep_count;
};
struct drm_v3d_submit_csd { u32 cfg[8]; };
struct CS { drm_v3d_submit_csd args; };
struct v3d_indirect_csd_info { v3d_bo *indirect; CS *job; u32 offset, wg_size, wg_uniform_offsets[3]; };
struct v3d_timestamp_query { u32 offset; dma_fence *syncobj; };
struct v3d_timestamp_query_info { int count; v3d_timestamp_query queries[1]; };
struct v3d_copy_query_results_info { bool do_64bit, availability_bit, do_partial; u32 offset, stride; };
struct v3d_performance_query_info { int count; v3d_timestamp_query queries[1]; u32 nperfmons, ncounters; };
struct v3d_cpu_job {
    v3d_job base;
    Kind job_type;
    v3d_indirect_csd_info indirect_csd;
    v3d_timestamp_query_info timestamp_query;
    v3d_copy_query_results_info copy;
    v3d_performance_query_info performance_query;
};
static void v3d_write_performance_query_result(v3d_cpu_job *, u8 *dst, int) {
    u64 v = 37;
    std::memcpy(dst, &v, sizeof(v));
}
// Typed forwarding matches the upstream C conversion from void*.
namespace before {
static void write_to_buffer_64(u64 *, unsigned, u64);
static void write_to_buffer_32(u32 *, unsigned, u32);
static void write_to_buffer_64(void *p, unsigned i, u64 v) {
    write_to_buffer_64(static_cast<u64 *>(p), i, v);
}
static void write_to_buffer_32(void *p, unsigned i, u32 v) {
    write_to_buffer_32(static_cast<u32 *>(p), i, v);
}
#include "before.inc"
}
namespace after {
static void write_to_buffer_64(u64 *, unsigned, u64);
static void write_to_buffer_32(u32 *, unsigned, u32);
static void write_to_buffer_64(void *p, unsigned i, u64 v) {
    write_to_buffer_64(static_cast<u64 *>(p), i, v);
}
static void write_to_buffer_32(void *p, unsigned i, u32 v) {
    write_to_buffer_32(static_cast<u32 *>(p), i, v);
}
#include "after.inc"
}
#undef max

struct Fixture {
    v3d_dev v{{}, 71, 10};
    Buffer a, b;
    Finish f{}, next{};
    CS cs{};
    v3d_cpu_job j{};
    Fixture(int mode) : a(v, mode & 1), b(v, mode & 2) {
        j.base.base.s_fence = &f;
        j.base.done_fence = &f.finished;
        j.base.v3d = &v;
        j.base.bo_count = 1;
        j.base.bo[0] = &a.bo;
        j.base.bo[1] = mode & 4 ? &a.bo : &b.bo;
        j.indirect_csd = {j.base.bo[1], &cs, 0, 17, {0, 1, 2}};
    }
    void finish(int err = 0) {
        CHECK(f.finished.error == err);
        v3d_job child{};
        child.base.s_fence = &next;
        child.prev_fence = &f.finished;
        CHECK(after::v3d_job_failed(&child) == (err != 0));
        CHECK(next.finished.error == err);
        a.t.check();
        b.t.check();
        CHECK(!live[0] && !live[1] && !a.bo.vaddr && !b.bo.vaddr);
    }
};
static void csd() {
    unsigned total = 0, maps[2]{}, ownership[2]{}, reads = 0, writes = 0;
    for (unsigned mode = 0; mode < 6; ++mode)
    for (unsigned mask = 0; mask < 8; ++mask)
    for (int zero = -1; zero < 3; ++zero)
    for (unsigned rev : {5u, 6u, 10u})
    for (unsigned pos = 0; pos < 17; ++pos)
    for (unsigned pass = 0; pass < 2; ++pass) {
        Fixture f(mode);
        f.v.rev = rev;
        auto &info = f.j.indirect_csd;
        info.offset = pos == 0 ? 0 : pos == 1 ? 8180 : PAGE_SIZE + 2 - pos;
        u32 values[] = {11, 3, 7};
        if (zero >= 0) values[zero] = 0;
        std::memcpy(f.a.data.data() + info.offset, values, 12);
        auto a = f.a.data, b = f.b.data;
        auto &dst = mode >= 4 ? a : b;
        const u32 targets[] = {1024, 1023, 2047};
        const bool active = zero < 0 && mask;
        for (unsigned i = 0; i < 3; ++i) {
            info.wg_uniform_offsets[i] = mask & (1u << i) ? targets[i] : U32_MAX;
            if (active && mask & (1u << i))
                std::memcpy(dst.data() + 4 * targets[i], &values[i], 4);
        }
        CHECK((pass ? after::v3d_cpu_job_bounds_check : before::v3d_cpu_job_bounds_check)(&f.j) == 0);
        (pass ? after::v3d_rewrite_csd_job_wg_counts_from_indirect :
                before::v3d_rewrite_csd_job_wg_counts_from_indirect)(&f.j);
        f.finish();
        for (int i = 0; i < 3; i++) CHECK(f.cs.args.cfg[i] == (values[i] << 16));
        CHECK(f.cs.args.cfg[4] == (zero < 0 ? 462u - (rev < 6) : 0u));
        CHECK(f.a.data == a && f.b.data == b);
        CHECK(f.a.t.cpu == int(f.a.bo.userptr));
        CHECK(f.b.t.cpu == int(f.b.bo.userptr && active && mode < 4));
        if (pass) {
            CHECK(f.a.t.maps == int(!f.a.bo.userptr));
            CHECK(f.b.t.maps == int(!f.b.bo.userptr && active && mode < 4));
            bool cross = info.offset % PAGE_SIZE + 12 > PAGE_SIZE;
            CHECK(f.a.t.reads == (f.a.bo.userptr ? 1 + int(cross) : 0));
            CHECK(f.a.t.writes + f.b.t.writes ==
                  (active && info.indirect->userptr ? __builtin_popcount(mask) : 0));
            reads += f.a.t.reads;
            writes += f.a.t.writes + f.b.t.writes;
            ++total;
        }
        maps[pass] += f.a.t.maps + f.b.t.maps;
        ownership[pass] += f.a.t.cpu + f.b.t.cpu;
    }
    CHECK(maps[0] > maps[1] && ownership[0] == ownership[1] && reads && writes);
    std::printf("CSD_PASS cases=%u vmaps=%u->%u sync_pairs=%u->%u page_reads=%u writes=%u\n",
                total, maps[0], maps[1], ownership[0], ownership[1], reads, writes);
}
static void bounds_and_errors() {
    unsigned total = 0, refused = 0, failures = 0;
    for (int mode : {1, 2, 3, 5})
    for (int mask = 0; mask < 8; ++mask) {
        Fixture f(mode);
        f.a.bo.read_only = f.a.bo.userptr;
        f.b.bo.read_only = f.b.bo.userptr;
        auto &info = f.j.indirect_csd;
        for (int i = 0; i < 3; ++i)
            info.wg_uniform_offsets[i] = mask & (1 << i) ? i : U32_MAX;
        CHECK(before::v3d_cpu_job_bounds_check(&f.j) == 0);
        bool reject = mask && info.indirect->read_only;
        CHECK(after::v3d_cpu_job_bounds_check(&f.j) == (reject ? -EACCES : 0));
        refused += reject;
        ++total;
        info.offset = 8181;
        CHECK(after::v3d_cpu_job_bounds_check(&f.j) == -EINVAL);
        info.offset = 8180;
        info.indirect->read_only = false;
        info.wg_uniform_offsets[2] = 2048;
        CHECK(after::v3d_cpu_job_bounds_check(&f.j) == -EINVAL);
    }
    for (int mode = 0; mode < 6; ++mode)
    for (int target = 0; target < 2; ++target) {
        Fixture f(mode);
        if (target && mode >= 4) continue;
        auto &obj = target ? f.b : f.a;
        if (obj.bo.userptr) continue;
        obj.t.fail = true;
        u32 values[] = {11, 3, 7};
        std::memcpy(f.a.data.data(), values, sizeof(values));
        auto a = f.a.data, b = f.b.data;
        after::v3d_rewrite_csd_job_wg_counts_from_indirect(&f.j);
        CHECK(f.a.data == a && f.b.data == b && obj.t.maps == 1);
        f.finish(-ENOMEM);
        ++failures;
    }
    std::printf("BOUNDS_PASS flags=%u read_only_rejects=%u extent_rejects=%u map_failures=%u\n",
                total, refused, total*2, failures);
}

static void queries() {
    unsigned ok = 0, denied = 0, failed = 0;
    for (int mode = 0; mode < 6; ++mode)
    for (auto kind : {V3D_CPU_JOB_TYPE_TIMESTAMP_QUERY, V3D_CPU_JOB_TYPE_RESET_TIMESTAMP_QUERY,
                      V3D_CPU_JOB_TYPE_COPY_TIMESTAMP_QUERY, V3D_CPU_JOB_TYPE_COPY_PERFORMANCE_QUERY})
    for (int problem = 0; problem < 4; ++problem) {
        bool copy = kind == V3D_CPU_JOB_TYPE_COPY_TIMESTAMP_QUERY;
        if (problem == 2 && (!copy || mode >= 4)) continue;
        Fixture f(mode);
        if (problem == 3 && !f.a.bo.userptr) continue;
        f.j.job_type = kind;
        f.j.base.bo_count = copy ? 2 : 1;
        f.j.copy = {true, true, false, 32, 16};
        f.j.timestamp_query = {1, {{0, &f.f.finished}}};
        f.j.performance_query = {1, {{0, &f.f.finished}}, 1, 1};
        f.a.bo.read_only = problem == 3;
        f.b.bo.read_only = f.b.bo.userptr;
        CHECK(before::v3d_cpu_job_bounds_check(&f.j) == 0);
        int rc = after::v3d_cpu_job_bounds_check(&f.j);
        if (problem == 3) {
            CHECK(rc == -EACCES);
            ++denied;
            continue;
        }
        CHECK(rc == 0);
        f.a.t.fail = problem == 1;
        f.b.t.fail = problem == 2;
        signals = 0;
        auto want = f.a.data, other = f.b.data;
        bool timestamp = kind == V3D_CPU_JOB_TYPE_TIMESTAMP_QUERY ||
                         kind == V3D_CPU_JOB_TYPE_RESET_TIMESTAMP_QUERY;
        if (!problem) {
            u64 value = timestamp ? (kind == V3D_CPU_JOB_TYPE_TIMESTAMP_QUERY ? 12345 : 0) : 37;
            if (copy) std::memcpy(&value, other.data(), 8);
            std::memcpy(want.data() + (timestamp ? 0 : 32), &value, 8);
            u64 ready = 1;
            if (!timestamp) std::memcpy(want.data() + 40, &ready, 8);
        }
        switch (kind) {
        case V3D_CPU_JOB_TYPE_TIMESTAMP_QUERY: after::v3d_timestamp_query(&f.j); break;
        case V3D_CPU_JOB_TYPE_RESET_TIMESTAMP_QUERY: after::v3d_reset_timestamp_queries(&f.j); break;
        case V3D_CPU_JOB_TYPE_COPY_TIMESTAMP_QUERY: after::v3d_copy_query_results(&f.j); break;
        case V3D_CPU_JOB_TYPE_COPY_PERFORMANCE_QUERY: after::v3d_copy_performance_query(&f.j); break;
        default: CHECK(false);
        }
        f.finish(problem ? -ENOMEM : 0);
        CHECK(f.a.data == want && f.b.data == other);
        CHECK(signals == unsigned(!problem && timestamp));
        CHECK(f.a.t.maps == 1 && f.b.t.maps == int(copy && mode < 4 && problem != 1));
        if (problem) ++failed; else ++ok;
    }
    std::printf("QUERY_PASS ok=%u read_only_rejects=%u map_failures=%u\n", ok, denied, failed);
}
int main() {
    csd();
    bounds_and_errors();
    queries();
    return 0;
}
