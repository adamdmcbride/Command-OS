// SPDX-License-Identifier: GPL-2.0
// ABI stubs for the extracted Linux driver arithmetic only. No device access.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
static_assert(sizeof(unsigned long) == 8);
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::fprintf(stderr, "FAIL line=%d %s\n", __LINE__, #x);                               \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)
#define WARN_ON(x) CHECK(!(x))
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define FIELD_GET(mask, v) ((mask) & (v))
#define max_t(t, a, b) std::max<t>(a, b)
extern "C" u32 command_sd_div(u64, u32, u32);
extern "C" u32 command_zs_scale(u32);
constexpr int SDHCI_SPEC_300 = 2, SDHCI_CLOCK_CONTROL = 44, SDHCI_PRESET_SDCLK_FREQ_MASK = 1023,
              SDHCI_PRESET_CLKGEN_SEL = 1024, SDHCI_PROG_CLOCK_MODE = 32,
              SDHCI_MAX_DIV_SPEC_200 = 256, SDHCI_MAX_DIV_SPEC_300 = 2046,
              SDHCI_QUIRK2_CLOCK_DIV_ZERO_BROKEN = 1, SDHCI_DIVIDER_SHIFT = 8,
              SDHCI_DIVIDER_HI_SHIFT = 6, SDHCI_DIV_MASK = 255, SDHCI_DIV_MASK_LEN = 8,
              SDHCI_DIV_HI_MASK = 768;
struct sdhci_host {
    u32 max_clk, clk_mul, version, quirks2;
    bool preset_enabled;
    u16 preset;
};
u16 sdhci_readw(sdhci_host *, int) { return 0; }
u16 sdhci_get_preset_value(sdhci_host *h) { return h->preset; }
u64 div_u64(u64 v, u32 d) { return v / d; }
struct macb {
    u32 max_tx_length;
};
struct sk_buff {
    u32 head, nr_frags, frags[17];
};
u32 skb_headlen(sk_buff *s) { return s->head; }
sk_buff *skb_shinfo(sk_buff *s) { return s; }
u32 skb_frag_size(const u32 *p) { return *p; }
struct xhci_hcd {
    u32 hci_version, quirks;
};
struct urb {
    u32 dev, ep;
};
constexpr unsigned XHCI_MTK_HOST = 1;
u32 xhci_usb_endpoint_maxp(u32, u32 ep) { return ep; }
bool is_power_of_2(u32 x) { return x && !(x & (x - 1)); }
unsigned __ffs(u32 x) { return __builtin_ctz(x); }
struct size_class {
    int objs_per_zspage;
    u32 command_scale;
};
struct zspage {
    int count;
};
int get_zspage_inuse(zspage *p) { return p->count; }
constexpr int ZS_INUSE_RATIO_0 = 0, ZS_INUSE_RATIO_100 = 11, LOAD_AVG_PERIOD = 32,
              LOAD_AVG_MAX = 47742;
u64 mul_u64_u32_shr(u64 a, u32 b, u32 s) { return (__uint128_t(a) * b) >> s; }

constexpr unsigned V3D_CSD_CFG012_WG_COUNT_SHIFT = 16;
using Words = std::array<u32, 32>;
struct v3d_bo {
    Words data;
    unsigned char *vaddr = nullptr;
    int maps = 0, unmaps = 0;
};
struct v3d_dev {
    u32 ver, rev;
};
struct drm_v3d_submit_csd {
    u32 cfg[8];
};
struct work {
    drm_v3d_submit_csd args;
};
struct v3d_indirect_csd_info {
    v3d_bo *indirect;
    work *job;
    u32 offset, wg_size, wg_uniform_offsets[3];
};
struct v3d_cpu_job {
    struct {
        v3d_bo *bo[1];
        v3d_dev *v3d;
    } base;
    v3d_indirect_csd_info indirect_csd;
};
v3d_bo *to_v3d_bo(v3d_bo *p) { return p; }
void v3d_get_bo_vaddr(v3d_bo *p) {
    p->maps++;
    p->vaddr = reinterpret_cast<unsigned char *>(p->data.data());
}
void v3d_put_bo_vaddr(v3d_bo *p) {
    p->unmaps += p->vaddr != nullptr;
    p->vaddr = nullptr;
}
namespace stock {
#include "stock.inc"
}
#define CONFIG_COMMAND_PI_IO 1
namespace changed {
#include "changed.inc"
}

static void storage() {
    int total = 0, rejected = 0, wide = 0;
    for (u32 base : {24000000u, 50000000u, 100000000u, 200000000u, 375000000u, 500000000u})
        for (u32 mul : {0u, 1u, 2u, 4u, 16u}) {
            sdhci_host h{base, mul, 2, 0, false, 0};
            u64 source = u64(base) * mul;
            auto check = [&](u32 hz) {
                u32 old = 0, now = 0;
                u16 before = stock::sdhci_calc_clk(&h, hz, &old);
                u16 after = changed::sdhci_calc_clk(&h, hz, &now);
                bool prog = false;
                u32 divisor = 1;
                if (mul) {
                    while (divisor <= 1024 && source / divisor > hz)
                        ++divisor;
                    prog = divisor <= 1024;
                }
                if (!prog) {
                    divisor = 1;
                    while (divisor < 2046 && base / divisor > hz)
                        divisor = divisor == 1 ? 2 : divisor + 2;
                }
                u32 raw = prog ? divisor - 1 : divisor / 2;
                u32 expected = (raw & 255) * 256 + ((raw >> 8) & 3) * 64 + (prog ? 32 : 0);
                CHECK(after == expected && now == (prog ? source : base) / divisor);
                if (before != after || old != now) {
                    if (source > UINT32_MAX)
                        ++wide;
                    else {
                        CHECK(mul && !prog && source / 1025 <= hz && source / 1024 > hz);
                        CHECK(before == 32);
                        ++rejected;
                    }
                }
                ++total;
            };
            for (unsigned i = 1; i <= 2046; i++) {
                u64 t = (mul ? source : base) / i;
                if (t > 0 && t < UINT32_MAX) {
                    check(t - 1);
                    check(t);
                    check(t + 1);
                }
            }
            for (unsigned t : {0u, 1u, 400000u, 25000000u, 50000000u, UINT32_MAX})
                check(t);
            if (source > UINT32_MAX)
                continue;
            for (unsigned v : {1u, 2u})
                for (unsigned preset = 0; preset < 2048; preset++) {
                    h.version = v;
                    h.preset_enabled = true;
                    h.preset = preset;
                    u32 old = 0, now = 0;
                    auto a = stock::sdhci_calc_clk(&h, 400000, &old);
                    auto b = changed::sdhci_calc_clk(&h, 400000, &now);
                    CHECK(a == b && old == now);
                    ++total;
                }
        }
    CHECK(rejected && wide);
    std::printf("SD_PASS cases=%d corrected_1025=%d wide=%d\n", total, rejected, wide);
}
static void transfer() {
    int count = 0, usb = 0;
    for (unsigned cap : {4040u, 4096u, 16320u}) {
        for (unsigned bytes = 0; bytes <= (1u << 22); ++bytes) {
            CHECK(changed::macb_tx_parts(bytes, cap) == bytes / cap + (bytes % cap != 0));
        }
    }
    std::puts("SPLIT_PASS cases=12582915");
    for (unsigned cap : {4040u, 16320u, 4096u}) {
        macb m{cap};
        for (unsigned n = 0; n <= 17; n++)
            for (u32 len : {0u, 1u, 60u, 1500u, 9000u, cap - 1, cap, cap + 1, 2 * cap, 65535u})
                for (u32 header : {0u, 42u, 54u, len})
                    for (unsigned mode : {0u, 1u, 2u}) {
                        if (header > len)
                            continue;
                        sk_buff s{len, n, {}};
                        for (unsigned i = 0; i < n; i++)
                            s.frags[i] = (i % 3 == 0 ? cap : len) + i;
                        unsigned tx = len;
                        for (unsigned i = 0; i < n; i++)
                            tx += s.frags[i];
                        if (mode == 1)
                            tx = std::max(60u, tx) + 4;
                        auto run = [&](auto fn) {
                            return fn(&m, &s, mode == 1, mode == 2, header, tx);
                        };
                        CHECK(run(stock::tx_parts) == run(changed::tx_parts));
                        ++count;
                    }
    }
    for (unsigned cap : {4040u, 16320u, 4096u}) {
        macb m{cap};
        for (unsigned n = 0; n <= 17; ++n)
            for (unsigned head : {0u, 64u, 1500u})
                for (unsigned chunk : {0u, 1u, 64u, 128u, 512u, 1024u, 4096u}) {
                    sk_buff s{head, n, {}};
                    unsigned total = head;
                    for (unsigned i = 0; i < n; i++)
                        total += (s.frags[i] = (i % 4 ? chunk : 0u));
                    auto orig = stock::tx_parts(&m, &s, false, false, 0, total);
                    CHECK(orig == changed::tx_parts(&m, &s, false, false, 0, total));
                    ++count;
                }
    }
    for (u32 version : {0x96u, 0x100u, 0x110u})
        for (u32 mtk : {0u, 1u})
            for (u32 packet = 1; packet <= 1024; packet++) {
                xhci_hcd host{version, mtk};
                urb u{0, packet};
                for (u32 length : {0u, 1u, packet - 1, packet, packet + 1, 65535u, 65536u, 65537u,
                                   1048576u, 2097152u, 30 * packet, 31 * packet - 1, 31 * packet,
                                   31 * packet + 1, 32 * packet, 32 * packet + 1})
                    for (u32 off : {0u, length / 2})
                        for (u32 chunk : {0u, 1u, packet, length - off}) {
                            if (chunk > length - off)
                                continue;
                            auto run = [&](auto fn) {
                                return std::min(
                                    31u, fn(&host, off, chunk, length, &u, off + chunk < length));
                            };
                            CHECK(run(stock::xhci_td_remainder) == run(changed::xhci_td_remainder));
                            ++usb;
                        }
            }
    std::printf("ETH_PASS cases=%d USB_PASS cases=%d\n", count, usb);
}
static void accounting() {
    unsigned mem = 0, cpu = 0;
    for (int n = 1; n <= 4100; n++) {
        size_class cls{n, command_zs_scale(n)};
        for (int i = 0; i <= n; i++) {
            zspage page{i};
            CHECK(stock::get_fullness_group(&cls, &page) ==
                  changed::get_fullness_group(&cls, &page));
            ++mem;
        }
    }
    for (u32 d1 = 1; d1 <= 1024; d1++)
        for (u32 d3 = 0; d3 < 1024; d3++)
            for (u64 p : {1ULL, 2ULL, 31ULL, 32ULL, 33ULL, 2016ULL, 2017ULL, 1ULL << 32}) {
                CHECK(stock::__accumulate_pelt_segments(p, d1, d3) ==
                      changed::__accumulate_pelt_segments(p, d1, d3));
                ++cpu;
            }
    std::printf("MEM_PASS cases=%u SCHED_PASS cases=%u\n", mem, cpu);
}
static void graphics() {
    int count = 0, old_leaks = 0, old_words = 0, old_maps = 0, new_maps = 0;
    for (unsigned ver : {70u, 71u, 72u})
        for (unsigned rev : {5u, 6u, 10u})
            for (unsigned mask = 0; mask < 8; mask++)
                for (int zero = -1; zero < 3; zero++)
                    for (unsigned spacing : {0u, 1u, 2u})
                        for (unsigned group : {1u, 16u, 33u, 256u, 1024u}) {
                            for (int mode : {0, 1}) {
                                v3d_dev dev{ver, rev};
                                v3d_bo a{}, b{};
                                a.data.fill(0x11223344);
                                b.data.fill(0xddccffee);
                                u32 values[3] = {3, 5, 7};
                                if (zero >= 0)
                                    values[zero] = 0;
                                std::copy_n(values, 3, a.data.begin() + 4);
                                auto *uniform = spacing == 0 ? &b : &a;
                                auto want_a = a.data, want_b = b.data;
                                work cmd{};
                                v3d_cpu_job job{{{&a}, &dev}, {uniform, &cmd, 16, group, {}}};
                                for (u32 i = 0; i < 3; i++) {
                                    auto dst = spacing == 2 ? 5 + i : 20 + i;
                                    bool write = (mask & (1u << i));
                                    job.indirect_csd.wg_uniform_offsets[i] =
                                        write ? dst : UINT32_MAX;
                                    if (write && zero < 0)
                                        (spacing ? want_a : want_b)[dst] = values[i];
                                }
                                if (mode)
                                    changed::v3d_rewrite_csd_job_wg_counts_from_indirect(&job);
                                else
                                    stock::v3d_rewrite_csd_job_wg_counts_from_indirect(&job);
                                for (int i = 0; i < 3; i++)
                                    CHECK(cmd.args.cfg[i] == (values[i] << 16));
                                u32 batches = zero >= 0 ? 0
                                                        : ((group + 15) / 16) * 105 -
                                                              (ver < 71 || (ver == 71 && rev < 6));
                                CHECK(cmd.args.cfg[4] == batches);
                                bool ok = a.data == want_a && b.data == want_b &&
                                          a.maps == a.unmaps && b.maps == b.unmaps;
                                if (mode) {
                                    CHECK(ok);
                                    ++count;
                                    new_maps += a.maps + b.maps;
                                    CHECK(a.maps == 1 &&
                                          b.maps == int(!spacing && zero < 0 && mask));
                                } else {
                                    old_maps += a.maps + b.maps;
                                    old_leaks += (a.maps != a.unmaps || b.maps != b.unmaps);
                                    old_words += (a.data != want_a || b.data != want_b);
                                    if (spacing != 2)
                                        CHECK(a.data == want_a && b.data == want_b);
                                    if (!spacing)
                                        CHECK(ok);
                                }
                            }
                        }
    CHECK(old_leaks == 2880 && old_words > 0 && old_maps > new_maps);
    std::printf("V3D_PASS cases=%d prior_unbalanced=%d prior_wrong_words=%d maps=%d->%d\n", count,
                old_leaks, old_words, old_maps, new_maps);
}

// CPU arithmetic only. The seed index walks a precomputed, changing input
// batch. Both functions see the same values and return a consumed checksum.
struct Input {
    macb nic;
    sk_buff skb;
    xhci_hcd usb;
    urb pipe;
    sdhci_host sd;
    size_class cls;
    zspage page;
    unsigned periods, d1, d3, request, length, part, tx;
};
using Batch = std::array<Input, 256>;
static Batch fixture() {
    Batch batch{};
    unsigned x = 3037;
    auto next = [&]() {
        x = x * 1664525u + 1013904223u;
        return x >> 8;
    };
    for (auto &b : batch) {
        b.nic = {16320};
        b.skb.head = 64 + next() % 1440;
        b.skb.nr_frags = next() % 6;
        for (auto &frag : b.skb.frags)
            frag = 1 + next() % 4096;
        b.tx = b.skb.head;
        for (unsigned i = 0; i < b.skb.nr_frags; ++i)
            b.tx += b.skb.frags[i];
        b.usb = {0x110, 0};
        b.pipe = {0, 1u << (6 + next() % 5)};
        b.sd = {375000000, 0, 2, 0, false, 0};
        int n = 2 + next() % 127;
        b.cls = {n, command_zs_scale(n)};
        b.page = {int(next() % (n + 1))};
        b.periods = next() % 8 ? 1 : 2 + next() % 63;
        b.d1 = 1 + next() % 1024;
        b.d3 = next() % 1024;
        b.request = std::array<u32, 4>{400000, 25000000, 50000000, 100000000}[next() % 4];
        b.length = 65537 + next() % 524288;
        b.part = 1 + next() % 65536;
    }
    return batch;
}

enum Path { SD, ETH, USB, MEM, CPU, SPLIT };

template <Path path, bool tuned> __attribute__((noinline)) static u32 one(Input &b) {
    if constexpr (path == SD) {
        u32 hz = 0;
        auto f = tuned ? changed::sdhci_calc_clk : stock::sdhci_calc_clk;
        unsigned reg = f(&b.sd, b.request, &hz);
        return hz ^ reg;
    } else if constexpr (path == ETH || path == SPLIT) {
        auto f = tuned ? changed::tx_parts : stock::tx_parts;
        return f(&b.nic, &b.skb, false, false, 0, b.tx);
    } else if constexpr (path == USB) {
        auto f = tuned ? changed::xhci_td_remainder : stock::xhci_td_remainder;
        return std::min(31u, f(&b.usb, 0, b.part, b.length, &b.pipe, true));
    } else if constexpr (path == MEM) {
        auto f = tuned ? changed::get_fullness_group : stock::get_fullness_group;
        return f(&b.cls, &b.page);
    } else {
        auto f = tuned ? changed::__accumulate_pelt_segments : stock::__accumulate_pelt_segments;
        return f(b.periods, b.d1, b.d3);
    }
}

template <Path path> static void measure(Batch &batch, const char *name) {
    using Clock = std::chrono::steady_clock;
    constexpr int pairs = 16;
    constexpr int loops = path == SD ? 128 : 2048;
    std::array<long long, pairs> original{}, proposed{};
    u64 expected = 0;
    for (int i = -2; i < pairs; ++i) {
        for (int j = 0; j < 2; ++j) {
            bool tuned = ((i + 2) % 2) != j;
            auto f = tuned ? one<path, true> : one<path, false>;
            u64 sum = 0;
            const auto start = Clock::now();
            for (int k = 0; k < loops; ++k)
                for (auto &in : batch)
                    sum += f(in);
            auto elapsed =
                std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
            if (i == -2 && !j)
                expected = sum;
            CHECK(sum == expected && elapsed > 0);
            if (i >= 0)
                (tuned ? proposed : original)[i] = elapsed;
        }
    }
    unsigned wins = 0;
    for (int i = 0; i < pairs; ++i) {
        std::printf("PAIR %s %d %lld %lld\n", name, i, original[i], proposed[i]);
        wins += proposed[i] < original[i];
    }
    std::sort(original.begin(), original.end());
    std::sort(proposed.begin(), proposed.end());
    std::printf("BENCH %s n=%zu checksum=%llu mid_pair_ns=%lld,%lld:%lld,%lld wins=%u/%d\n", name,
                loops * batch.size(), (unsigned long long)expected, original[7], original[8],
                proposed[7], proposed[8], wins, pairs);
}

int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--bench") {
        Batch batch = fixture();
        measure<SD>(batch, "sd");
        measure<ETH>(batch, "ethernet");
        measure<USB>(batch, "usb");
        measure<MEM>(batch, "memory");
        measure<CPU>(batch, "scheduler");
        for (auto &b : batch) {
            b.tx = b.skb.head = 17000 + b.d1;
            for (unsigned i = 0; i < b.skb.nr_frags; ++i) {
                b.skb.frags[i] += (i + 1) * 16320;
                b.tx += b.skb.frags[i];
            }
        }
        measure<SPLIT>(batch, "split");
        return 0;
    }
    if (argc != 1)
        return 64;
    storage();
    transfer();
    accounting();
    graphics();
}
