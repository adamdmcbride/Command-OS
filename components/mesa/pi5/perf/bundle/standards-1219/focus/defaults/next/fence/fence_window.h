// SPDX-License-Identifier: MIT
// Private non-scoring build. Classify only waits on the calling thread.
#pragma once
#ifdef COMMAND_GRAPH_WSI_TIMING
#include <cstdint>
#include <cstdio>
namespace command_fence {
enum Kind { other, frame, transfer };
inline thread_local Kind active = other;
struct Scope {
    const Kind saved;
    explicit Scope(Kind k) : saved(active) { active = k; }
    ~Scope() { active = saved; }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;
};

struct Waits {
    struct Bucket {
        uint64_t probes = 0, waits = 0, sum = 0, peak = 0;
    };
    Bucket rows[3]{};
    uint64_t errors = 0, status_us = 0, reset_us = 0;

    void probe(uint64_t begin, uint64_t end, bool ok) {
        ++rows[active].probes;
        status_us += end - begin;
        errors += !ok || end < begin;
    }
    void blocked(uint64_t begin, uint64_t end) {
        Bucket &b = rows[active];
        ++b.waits;
        const uint64_t elapsed = end - begin;
        b.sum += elapsed;
        if (b.peak < elapsed) b.peak = elapsed;
        errors += end < begin;
    }
    void reset(uint64_t begin, uint64_t end, bool ok) {
        reset_us += end - begin;
        errors += !ok || end < begin;
    }
    void emit(uint64_t thread, uint64_t end, unsigned depth) const {
#define FENCE_ROW(i) (unsigned long long)rows[i].probes, (unsigned long long)rows[i].waits, \
        (unsigned long long)rows[i].sum, (unsigned long long)rows[i].peak
        std::fprintf(stdout, "GRAPH_FENCE thread=%llu end_us=%llu depth=%u errors=%llu"
                " frame=%llu/%llu/%llu/%llu transfer=%llu/%llu/%llu/%llu"
                " other=%llu/%llu/%llu/%llu status_us=%llu reset_us=%llu\n",
                (unsigned long long)thread, (unsigned long long)end, depth,
                (unsigned long long)errors, FENCE_ROW(frame), FENCE_ROW(transfer),
                FENCE_ROW(other), (unsigned long long)status_us, (unsigned long long)reset_us);
#undef FENCE_ROW
    }
};
} // namespace command_fence
#endif
