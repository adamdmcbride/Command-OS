// SPDX-License-Identifier: MIT
// Compile with -std=gnu++20 -Ibefore or -Iafter. See README.md.
// Each fence carries the set of producer tokens that must complete.
// Source bodies are unedited extracts from the selected driver revision.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <vector>
#include "stack_array.h"
#ifdef NDEBUG
#error This regression requires assertions
#endif

enum VkResult {
    VK_SUCCESS, VK_ERROR_DEVICE_LOST, VK_ERROR_OUT_OF_HOST_MEMORY,
    VK_ERROR_OUT_OF_DEVICE_MEMORY
};
constexpr uint32_t VK_SYNC_IS_TIMELINE = 1;
enum v3dv_queue_type { V3DV_QUEUE_CL, V3DV_QUEUE_CSD, V3DV_QUEUE_TFU,
                       V3DV_QUEUE_CPU, V3DV_QUEUE_COUNT };
enum { V3DV_JOB_TYPE_GPU_CSD = 1, V3DV_BARRIER_COMPUTE_BIT = 1,
       V3DV_BARRIER_GRAPHICS_BIT = 2, V3DV_BARRIER_CPU_BIT = 4,
       V3DV_BARRIER_TRANSFER_BIT = 8 };
struct vk_sync { uint32_t flags, syncobj; };
struct vk_sync_wait { vk_sync *sync; uint64_t wait_value; };
struct vk_sync_signal { vk_sync *sync; uint64_t signal_value; };
struct vk_device { bool lost; };
struct vk_queue { vk_device *device; };
struct v3dv_device { vk_device vk; int fd; };
struct v3dv_barrier_state {};
struct v3dv_pending_wait { uint32_t queues, sync; };
struct v3dv_queue {
    vk_queue vk;
    v3dv_device *device;
    struct { bool first[4]; uint32_t syncs[4]; } last_job_syncs;
    uint32_t pending_wait, pending_wait_queues;
    v3dv_pending_wait pending[V3DV_QUEUE_COUNT];
    v3dv_barrier_state pending_barrier;
};
struct v3dv_job {
    v3dv_queue_type engine;
    int type = 0;
    uint32_t serialize = 0;
    bool suspending = false, resuming = false;
};
struct v3dv_cmd_buffer {
    std::vector<v3dv_job *> jobs;
    struct { v3dv_barrier_state barrier; } state;
};
struct vk_queue_submit {
    uint32_t wait_count;
    vk_sync_wait *waits;
    uint32_t signal_count;
    vk_sync_signal *signals;
    uint32_t command_buffer_count;
    v3dv_cmd_buffer **command_buffers;
    uint32_t perf_pass_index;
};
struct v3dv_submit_sync_info {
    uint32_t wait_count;
    vk_sync_wait *waits;
    uint32_t *wait_handles;
    uint32_t signal_count;
    vk_sync_signal *signals;
};

enum Failure { None, Create, WaitTransfer, SignalTransfer, Immediate,
               Export, Merge, Import, Reset };
struct State {
    Failure failure;
    uint32_t next_handle = 100;
    int next_fd = 0;
    std::map<uint32_t, unsigned> fences;
    std::map<int, unsigned> descriptors;
    std::vector<unsigned> job_inputs;
    unsigned rescued = 0;
    unsigned skip = 0;
    bool fail(Failure site) {
        if (failure != site) return false;
        if (skip) { --skip; return false; }
        failure = None;
        return true;
    }
    int descriptor(unsigned value) {
        descriptors.emplace(next_fd, value);
        return next_fd++;
    }
} state;

static int drmSyncobjCreate(int, int, uint32_t *out) {
    if (state.fail(Create)) return -1;
    *out = state.next_handle++;
    state.fences.emplace(*out, 0x80000000u);
    return 0;
}
static int drmSyncobjDestroy(int, uint32_t h) {
    assert(state.fences.erase(h) == 1);
    return 0;
}
static int drmSyncobjSignal(int, uint32_t *h, int n) {
    assert(n == 1);
    if (state.fail(Immediate)) return -1;
    state.fences.at(*h) = 0;
    return 0;
}
static int drmSyncobjTransfer(int, uint32_t dst, uint64_t point,
                              uint32_t src, uint64_t from, int) {
    assert((point == 0 && from == 7) || (point == 9 && from == 0));
    if (state.fail(point ? SignalTransfer : WaitTransfer)) return -1;
    state.fences.at(dst) = state.fences.at(src);
    return 0;
}
static int drmSyncobjExportSyncFile(int, uint32_t h, int *fd) {
    if (state.fail(Export)) return -1;
    *fd = state.descriptor(state.fences.at(h));
    return 0;
}
static int drmSyncobjImportSyncFile(int, uint32_t h, int fd) {
    if (state.fail(Import)) return -1;
    state.fences.at(h) = state.descriptors.at(fd);
    return 0;
}
static int sync_merge(const char *, int a, int b) {
    if (state.fail(Merge)) return -1;
    return state.descriptor(state.descriptors.at(a) | state.descriptors.at(b));
}
static void close_test_fd(int fd) { assert(state.descriptors.erase(fd) == 1); }
static vk_sync *vk_sync_as_drm_syncobj(vk_sync *sync) { return sync; }
static bool vk_device_is_lost(vk_device *vk) { return vk->lost; }
static VkResult vk_device_check_status(vk_device *vk) {
    if (state.fail(Reset)) vk->lost = true;
    return vk->lost ? VK_ERROR_DEVICE_LOST : VK_SUCCESS;
}
[[maybe_unused]] static VkResult vk_queue_set_lost(vk_queue *q, const char *) {
    q->device->lost = true;
    return VK_ERROR_DEVICE_LOST;
}
static VkResult vk_sync_signal(vk_device *vk, vk_sync *sync, uint64_t value) {
    assert(vk->lost && value == (sync->flags ? 9u : 0u));
    state.fences.at(sync->syncobj) = 0;
    ++state.rescued;
    return VK_SUCCESS;
}

#define close close_test_fd
#define MESA_TRACE_FUNC() ((void)0)
#define vk_error(where,result) (result)
#define mesa_loge(...) std::abort()
#define container_of(ptr,type,member) reinterpret_cast<type *>(ptr)
#define list_for_each_entry_safe(type,it,head,member) for (type *it : *(head))
#define v3d_X(info,name) name
#define cmd_buffer_prepare_suspend_job_for_submit(job) (std::abort(), (job))
#define job_patch_resume(...) std::abort()
#define v3dv_merge_barrier_state(...) ((void)0)
static VkResult queue_handle_job(v3dv_queue *, v3dv_job *, uint32_t,
                                 v3dv_barrier_state *, v3dv_submit_sync_info *);
#include "bodies.inc"
#undef close

static VkResult queue_handle_job(v3dv_queue *queue, v3dv_job *job, uint32_t,
                                 v3dv_barrier_state *, v3dv_submit_sync_info *info) {
    uint32_t handles[32];
    assert(info->wait_count <= 26);
    uint32_t count = gather_in_syncs(queue, job, job->engine, nullptr, 0, info, handles);
    unsigned dependencies = 0;
    for (uint32_t i = 0; i < count; i++)
        dependencies |= state.fences.at(handles[i]);
    state.job_inputs.push_back(dependencies);
    queue->last_job_syncs.first[job->engine] = false;
    auto out = job->type == V3DV_JOB_TYPE_GPU_CSD ? V3DV_QUEUE_CSD : job->engine;
    queue->last_job_syncs.first[out] = false;
    state.fences.at(queue->last_job_syncs.syncs[out]) |= dependencies;
    return VK_SUCCESS;
}

struct Trial {
    v3dv_device device{};
    v3dv_queue queue{};
    vk_sync binary{0,10}, timeline{1,11}, signal{0,12}, point{1,13};
    Trial() {
        state = State{};
        queue.device = &device;
        queue.vk.device = &device.vk;
        for (unsigned i = 0; i != 4; i++) {
            queue.last_job_syncs.syncs[i] = i + 1;
            state.fences[i+1] = 1u << i;
        }
        state.fences[10] = 16;
        state.fences[11] = 32;
        state.fences[12] = state.fences[13] = 0x80000000u;
    }
    ~Trial() {
        destroy_queue_syncs(&queue);
        assert(state.descriptors.empty() && state.fences.size() == 4);
        for (auto h : {10,11,12,13}) assert(state.fences.count(h) == 1);
    }
    VkResult submit(std::vector<vk_sync_wait> waits, bool outputs,
                    std::vector<v3dv_job> jobs = {}, bool empty_buffer = false) {
        struct vk_sync_signal signals[] = {{&signal,0}, {&point,9}};
        v3dv_cmd_buffer cmd{};
        for (auto &job : jobs) cmd.jobs.push_back(&job);
        auto *ptr = &cmd;
        vk_queue_submit sub{uint32_t(waits.size()), waits.data(), outputs ? 2u : 0u,
                            signals, uint32_t(!jobs.empty() || empty_buffer), &ptr, 0};
        auto result = v3dv_queue_driver_submit(&queue.vk, &sub);
        assert(state.descriptors.empty());
        return result;
    }
};

int main() {
    unsigned loss_misses = 0, carry_misses = 0;
    for (auto fault : {WaitTransfer, SignalTransfer, Export, Merge, Import, Immediate, Reset}) {
        Trial t;
        state.failure = fault;
        auto result = t.submit({{&t.timeline, fault == Immediate ? 0u : 7u}}, true,
                                {{V3DV_QUEUE_CL}});
        assert(state.failure == None);
        if (!t.device.vk.lost || state.rescued != 2 || result != VK_SUCCESS) {
            assert(fault != Reset);
            ++loss_misses;
        } else {
            const auto jobs = state.job_inputs.size();
            assert(t.submit({}, true, {{V3DV_QUEUE_TFU}}) == VK_SUCCESS);
            assert(state.job_inputs.size() == jobs && state.rescued == 4);
        }
    }
    {
        Trial t;
        state.failure = Create;
        assert(t.submit({{&t.timeline,7}}, true) == VK_ERROR_OUT_OF_HOST_MEMORY);
        assert(!t.device.vk.lost && !state.rescued && state.job_inputs.empty());
    }
    {
        Trial t;
        // Nonempty control. Includes caller waits and every internal barrier.
        assert(t.submit({{&t.timeline,7}, {&t.binary,0}}, true,
                        {{V3DV_QUEUE_CL,0,15}}) == VK_SUCCESS);
        assert(state.job_inputs == std::vector<unsigned>{63});
        assert(state.fences.at(12) == 63 && state.fences.at(13) == 63);
        assert(state.fences.size() == 8 || state.fences.size() == 9);
    }
    for (bool empty : {false,true}) {
        Trial t;
        assert(t.submit({{&t.timeline,7}}, false, {}, empty) == VK_SUCCESS);
        state.fences.at(11) = 64; // Caller changes the source after submit.
        assert(t.submit({{&t.binary,0}}, true, {}, empty) == VK_SUCCESS);
        if (state.fences.at(12) != 63 || state.fences.at(13) != 63) ++carry_misses;
        state.fences.at(10) = 128;
        assert(t.submit({},true) == VK_SUCCESS);
        if (state.fences.at(12) != 63 || state.fences.at(13) != 63) ++carry_misses;
        for (auto engine : {V3DV_QUEUE_CL,V3DV_QUEUE_TFU,V3DV_QUEUE_CPU,V3DV_QUEUE_CSD}) {
            assert(t.submit({},false,{{engine},{engine}}) == VK_SUCCESS);
            if (state.job_inputs[state.job_inputs.size()-2] != 48) ++carry_misses;
            assert(state.job_inputs.back() == 0);
        }
        assert(state.fences.size() == 8);
    }
    {
        Trial t;
        assert(t.submit({{&t.binary,0}}, false) == VK_SUCCESS);
        assert(t.submit({}, false, {{V3DV_QUEUE_CPU}}) == VK_SUCCESS);
        assert(t.submit({}, false, {{V3DV_QUEUE_CPU,V3DV_JOB_TYPE_GPU_CSD}}) == VK_SUCCESS);
        if (state.job_inputs.back() != 16) ++carry_misses;
    }
    unsigned mixed_misses = 0, transition_misses = 0, checks = 0;
    for (unsigned pattern = 0; pattern < 4096; pattern++) {
        Trial t;
        unsigned expected[4] = {};
        bool mismatch = false;
        for (unsigned step = 0; step < 4; step++) {
            const unsigned mask = step == 3 ? 15 : (pattern >> (4 * step)) & 15;
            const unsigned token = step == 3 ? 0 : 16u << step;
            state.fences.at(10) = token;
            std::vector<vk_sync_wait> waits;
            if (token) waits.push_back({&t.binary,0});
            std::vector<v3dv_job> jobs;
            std::vector<unsigned> inputs;
            for (unsigned i = 0; i < 4; i++) {
                expected[i] |= token;
                if (!(mask & (1u << i))) continue;
                auto engine = static_cast<v3dv_queue_type>(i);
                jobs.push_back({engine});
                jobs.push_back({engine});
                inputs.push_back(expected[i]);
                inputs.push_back(0);
                expected[i] = 0;
            }
            state.job_inputs.clear();
            assert(t.submit(waits, true, jobs) == VK_SUCCESS);
            assert(!t.device.vk.lost && !state.rescued);
            const unsigned all = step < 3 ? (32u << step) - 1 : 127;
            mismatch |= state.job_inputs != inputs ||
                        state.fences.at(12) != all || state.fences.at(13) != all;
            assert(state.fences.size() <= 12);
            checks++;
        }
        assert(state.fences.size() == 8);
        mixed_misses += mismatch;
    }
    {
        Trial t;
        // This dispatch is the first CSD even though CPU already ran.
        assert(t.submit({{&t.binary,0}}, false,
                        {{V3DV_QUEUE_CPU},{V3DV_QUEUE_CPU,V3DV_JOB_TYPE_GPU_CSD}}) == VK_SUCCESS);
        if (state.job_inputs != std::vector<unsigned>{16,16}) ++transition_misses;
    }
    {
        Trial t;
        // A pending CSD dependency survives the earlier CPU-only batch.
        assert(t.submit({{&t.timeline,7}}, false, {{V3DV_QUEUE_CPU}}) == VK_SUCCESS);
        assert(t.submit({{&t.binary,0}}, false, {{V3DV_QUEUE_CL}}) == VK_SUCCESS);
        assert(t.submit({}, false, {{V3DV_QUEUE_CPU,V3DV_JOB_TYPE_GPU_CSD}}) == VK_SUCCESS);
        if (state.job_inputs != std::vector<unsigned>{32,48,48}) ++transition_misses;
    }
    {
        Trial t;
        // Explicit call-site waits must survive even when neither engine is first.
        uint32_t api[] = {10}, handles[8]{};
        v3dv_submit_sync_info info{1,nullptr,api,0,nullptr};
        vk_sync_wait extra{&t.timeline,0};
        v3dv_job job{V3DV_QUEUE_CPU,V3DV_JOB_TYPE_GPU_CSD,15};
        auto n = gather_in_syncs(&t.queue,&job,V3DV_QUEUE_CPU,&extra,1,&info,handles);
        assert(n == 5 && handles[0] == 11);
        for (unsigned i=1; i<=4; i++) assert(handles[i] == i);
    }
    // Fault injection only on paths where the new grouped snapshots exist.
    for (auto fault : {Create, Import}) {
        Trial t;
        assert(t.submit({{&t.binary,0}}, false, {{V3DV_QUEUE_CL}}) == VK_SUCCESS);
        if (!t.queue.pending[0].sync) continue;
        const auto original = state.fences;
        state.failure = fault;
        state.skip = 1; // Fail after the first replacement was created.
        const auto result = t.submit({{&t.binary,0}}, false);
        assert(state.failure == None && state.fences == original);
        if (fault == Create)
            assert(result == VK_ERROR_OUT_OF_HOST_MEMORY && !t.device.vk.lost);
        else
            assert(result == VK_SUCCESS && t.device.vk.lost);
    }
    std::printf("loss_misses=%u carry_misses=%u mixed_misses=%u transition_misses=%u batch_checks=%u\n",
                loss_misses,carry_misses,mixed_misses,transition_misses,checks);
    return loss_misses || carry_misses || mixed_misses || transition_misses;
}
