// SPDX-License-Identifier: GPL-2.0-only
// Replay the actual r28 data-queue loop without DMA, MMIO or device access.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
using u32 = uint32_t;
using u64 = uint64_t;
#define REQUIRE(x)                                                                             \
    do {                                                                                       \
        if (!(x)) {                                                                            \
            std::fprintf(stderr, "check %d\n", __LINE__);                                      \
            std::abort();                                                                      \
        }                                                                                      \
    } while (0)
struct xhci_hcd {
    u32 hci_version, quirks;
};
struct urb {
    u32 dev, ep, transfer_buffer_length;
    bool in, idt;
    u64 data;
    void *transfer_buffer;
};
struct scatterlist {
    u64 addr;
    u32 size;
    scatterlist *next;
};
struct Segment {
    u64 bounce_dma;
};
struct Entry {
    bool link;
};
struct TD {
    Segment *bounce_seg;
    Entry *end_trb;
    Segment *end_seg;
};
struct Block {
    u32 lo, hi, length, flags, chain;
    bool operator==(const Block &) const = default;
};
struct Ring {
    Entry *enqueue;
    Segment *enq_seg;
    u32 bounce_buf_len, cycle_state, n;
    Block blocks[128];
};
constexpr u32 XHCI_MTK_HOST = 1, TRB_CYCLE = 1, TRB_ISP = 4, TRB_CHAIN = 16, TRB_IOC = 32,
              TRB_IDT = 64, TRB_NORMAL = 1;
#define DIV_ROUND_UP(x, y) (((x) + (y) - 1) / (y))
#define min_t(t, x, y) std::min<t>(x, y)
u32 xhci_usb_endpoint_maxp(u32, u32 ep) { return ep; }
u32 TRB_TYPE(u32 x) { return x << 10; }
u32 TRB_BUFF_LEN_UP_TO_BOUNDARY(u64 a) { return 65536 - (a & 65535); }
u32 TRB_LEN(u32 n) { return n; }
u32 TRB_TD_SIZE(u32 x) { return std::min(x, 31u) << 17; }
u32 TRB_INTR_TARGET(u32 x) { return x << 22; }
bool trb_is_link(Entry *e) { return e->link; }
bool xhci_urb_suitable_for_idt(urb *u) { return u->idt; }
bool usb_urb_dir_in(urb *u) { return u->in; }
void le64_to_cpus(u64 *) {}
u32 lower_32_bits(u64 x) { return u32(x); }
u32 upper_32_bits(u64 x) { return x >> 32; }
u32 sg_dma_len(scatterlist *s) { return s->size; }
u64 sg_dma_address(scatterlist *s) { return s->addr; }
static u64 walks;
template <bool trace> __attribute__((noinline)) scatterlist *advance(scatterlist *s) {
    if constexpr (trace)
        ++walks;
    return s->next;
}
// Mirror the split and bounce length rules. No simulated DMA side effects.
bool xhci_align_td(xhci_hcd *, urb *u, u32 offset, u32 *size, Segment *, u32 packet) {
    u32 mod = (offset + *size) % packet;
    if (!mod)
        return false;
    if (*size > mod) {
        *size -= mod;
        return false;
    }
    *size = std::min(packet - offset % packet, u->transfer_buffer_length - offset);
    return true;
}
__attribute__((noinline)) void queue_trb(xhci_hcd *, Ring *r, bool chain, u32 lo, u32 hi,
                                         u32 length, u32 flags) {
    REQUIRE(r->n < 128);
    r->blocks[r->n++] = {lo, hi, length, flags, chain};
    ++r->enqueue;
}
#include "remainder.inc"
struct Request {
    xhci_hcd host;
    urb pipe;
    scatterlist parts[16];
    u32 segments, start;
    bool zero;
    Entry entries[130];
    Segment seg;
};
struct Result {
    Ring ring;
    TD td;
    u32 count;
};
#define sg_next(s) advance<trace>(s)
template <bool changed, bool trace>
__attribute__((noinline)) void replay(Request &r, Result &out) {
    auto *xhci = &r.host;
    auto *urb = &r.pipe;
    auto *td = &out.td;
    auto *ring = &out.ring;
    ring->enqueue = r.entries;
    ring->enq_seg = &r.seg;
    ring->cycle_state = r.start;
    ring->bounce_buf_len = urb->ep;
    ring->n = 0;
    *td = {};
    u32 num_sgs = r.segments, start_cycle = r.start, full_len = urb->transfer_buffer_length;
    auto *sg = num_sgs ? r.parts : nullptr;
    u32 block_len = sg ? sg->size : full_len, enqd_len, trb_buff_len, field, length_field,
        remainder;
    u64 addr = r.parts[0].addr, send_addr = addr;
    int sent_len;
    bool more_trbs_coming = true, first_trb = true, need_zero_pkt = r.zero;
    if constexpr (changed) {
#include "trial.inc"
    } else {
#include "stock.inc"
    }
    out.count = enqd_len;
}
static void make(Request &r, u32 seed, u32 parts, u32 bytes, bool links) {
    r = {};
    r.host = {std::array<u32, 3>{0x96, 0x100, 0x110}[seed % 3], (seed / 3) & 1};
    r.start = seed & 1;
    r.zero = seed & 4;
    r.segments = parts;
    r.seg = {0x1234000000ULL};
    u32 total = 0;
    for (u32 i = 0; i < std::max(1u, parts); ++i) {
        u32 n = bytes ? bytes : 1 + (seed * 7919 + i * 1531) % 130000;
        r.parts[i] = {0x200000000ULL + (u64(i) << 20) + ((seed * 65521 + i * 31) & 65535), n,
                      i + 1 < parts ? &r.parts[i + 1] : nullptr};
        total += n;
    }
    if (!bytes && seed % 7 == 0)
        total -= total / (1 + (seed % 9));
    r.pipe = {0,
              1u << (seed % 11),
              total,
              bool(seed & 2),
              !parts && total <= 8 && !(seed & 2),
              0x12345678,
              nullptr};
    r.pipe.transfer_buffer = &r.pipe.data;
    if (links)
        r.entries[1 + seed % 7].link = true;
}
static void check() {
    u64 cases = 0, bounces = 0, elided = 0, zero = 0, idt = 0, blocks = 0;
    for (u32 seed = 0; seed < 4096; ++seed)
        for (u32 parts : {0u, 1u, 2u, 4u, 16u})
            for (u32 bytes : {0u, 1u, 8u, 512u, 1024u, 65535u, 65536u, 65537u})
                for (bool link : {false, true}) {
                    Request r;
                    make(r, seed, parts, bytes, link);
                    if (r.pipe.idt)
                        r.parts[0].addr &= ~65535ULL;
                    Result a{}, b{};
                    walks = 0;
                    replay<false, true>(r, a);
                    auto old = walks;
                    walks = 0;
                    replay<true, true>(r, b);
                    REQUIRE(walks <= old && a.count == r.pipe.transfer_buffer_length &&
                            a.count == b.count);
                    REQUIRE(a.ring.n == b.ring.n && b.ring.n && a.td.end_seg == b.td.end_seg);
                    REQUIRE(a.td.end_trb == b.td.end_trb &&
                            a.td.end_trb == r.entries + b.ring.n - 1);
                    REQUIRE(a.td.bounce_seg == b.td.bounce_seg);
                    u64 observed = 0;
                    for (u32 i = 0; i < b.ring.n; ++i) {
                        auto &x = b.ring.blocks[i];
                        REQUIRE(x == a.ring.blocks[i]);
                        bool last = i + 1 == b.ring.n;
                        REQUIRE(bool(x.flags & TRB_IOC) == last &&
                                bool(x.flags & TRB_CHAIN) != last);
                        REQUIRE(x.chain == (!last || r.zero));
                        observed += x.length & 131071;
                    }
                    REQUIRE(observed == b.count);
                    blocks += b.ring.n;
                    elided += old - walks;
                    bounces += bool(b.td.bounce_seg);
                    zero += !b.count;
                    idt += r.pipe.idt;
                    ++cases;
                }
    REQUIRE(elided && bounces && zero && idt);
    std::printf("PASS requests=%lu blocks=%lu bounces=%lu zero=%lu idt=%lu saved=%lu\n", cases,
                blocks, bounces, zero, idt, elided);
}
int main(int argc, char **argv) {
    if (argc == 1) {
        check();
        return 0;
    }
    if (argc != 2 || std::string_view(argv[1]) != "--bench")
        return 64;
    using Clock = std::chrono::steady_clock;
    std::array<Request, 128> batch;
    Result result{};
    for (u32 group = 0; group < 8; ++group) {
        for (u32 j = 0; j < batch.size(); ++j) {
            u32 parts = std::array<u32, 8>{0, 0, 1, 2, 4, 16, 1 + j % 16, 1 + j % 16}[group];
            make(batch[j], j + 1, parts,
                 group == 0   ? 1024
                 : group == 1 ? 1048576
                 : group >= 6 ? 0
                              : 4096,
                 group == 7);
            batch[j].host = {0x110, 0};
            batch[j].pipe.ep = 1024;
        }
        for (int k = -2; k < 16; ++k) {
            u64 sums[2]{}, ns[2]{};
            for (int i = 0; i < 2; ++i) {
                int arm = i ^ ((k + 2) & 1);
                auto f = arm ? replay<true, false> : replay<false, false>;
                auto t = Clock::now();
                for (int n = 0; n < 1024; ++n)
                    for (auto &r : batch) {
                        f(r, result);
                        sums[arm] += result.count + result.ring.n;
                    }
                ns[arm] = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t)
                              .count();
            }
            REQUIRE(sums[0] == sums[1] && ns[0] && ns[1]);
            if (k >= 0)
                std::printf("%u %d %lu %lu %lu\n", group, k, ns[0], ns[1], sums[0]);
        }
    }
}
