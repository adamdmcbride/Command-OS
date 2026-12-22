// SPDX-License-Identifier: GPL-2.0
// Userspace-only alternatives to the three excluded experiments.
// types.inc is the ABI prefix of ../verify.cpp. stock.inc comes from ../extract.rs.
#include "types.inc"
namespace original {
#include "stock.inc"
}

// ceil(a/L)+ceil(b/L) <= ceil((a+b)/L)+1. Count a possible LSO
// header separately. This shortcut only decides whether the ring fits.
// If the upper bound does not fit, use the exact original count.
static bool fits(macb *m, sk_buff *s, bool fcs, bool lso, unsigned header,
                 unsigned bytes, unsigned space) {
    unsigned limit = m->max_tx_length;
    unsigned bound = 1 + (bytes ? (bytes - 1) / limit : 0);
    if (!fcs) bound += s->nr_frags + unsigned(lso);
    return space >= bound || original::tx_parts(m, s, fcs, lso, header, bytes) <= space;
}

// Compute invariants once for a bulk TD with multiple TRBs. Use
// the unchanged routine for legacy and MTK devices and singletons.
struct Bulk {
    xhci_hcd *host;
    urb *u;
    u32 length, maxp, packets;
    Bulk(xhci_hcd *h, urb *p, u32 len, unsigned spans)
        : host(h), u(p), length(len), maxp(0), packets(0) {
        if (spans > 1 && h->hci_version >= 0x100 && !(h->quirks & XHCI_MTK_HOST)) {
            maxp = xhci_usb_endpoint_maxp(p->dev, p->ep);
            packets = DIV_ROUND_UP(len, maxp);
        }
    }
    u32 remaining(u32 off, u32 chunk, bool more) const {
        if (!maxp) return original::xhci_td_remainder(host, off, chunk, length, u, more);
        if (!more || (!off && !chunk) || chunk == length) return 0;
        return packets - (off + chunk) / maxp;
    }
};

// Integer floor(floor(100*i/n)/10) is floor(10*i/n). The final
// group is 11 when full. A valid zspage always has n >= 1.
static unsigned group(unsigned i, unsigned n) {
    return 10u * i / n + unsigned(i != 0);
}

struct Request {
    macb nic;
    sk_buff frame;
    xhci_hcd host;
    urb pipe;
    u32 bytes, slots, chunk;
    size_class cls;
    zspage page;
};
using Requests = std::array<Request, 256>;
static Requests fixture() {
    Requests inputs{};
    u32 seed = 71;
    auto rand = [&] { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    for (auto &r : inputs) {
        r.nic = {16320};
        r.frame.head = r.bytes = 64 + rand() % 1437;
        r.frame.nr_frags = rand() % 6;
        for (unsigned j = 0; j < r.frame.nr_frags; ++j)
            r.bytes += (r.frame.frags[j] = 1 + rand() % 32768);
        r.slots = rand() % 128;
        r.host = {0x110, 0};
        r.pipe = {0, 1u << (6 + rand() % 5)};
        r.chunk = 4000 + rand() % 60000;
        r.cls.objs_per_zspage = 2 + rand() % 127;
        r.page.count = rand() % (r.cls.objs_per_zspage + 1);
    }
    return inputs;
}
static void validate() {
    unsigned mem = 0, eth = 0, usb = 0;
    for (int n = 1; n <= 4100; ++n) {
        size_class c{n, 0};
        for (int i = 0; i <= n; ++i) {
            zspage p{i};
            CHECK(group(i, n) == unsigned(original::get_fullness_group(&c, &p)));
            ++mem;
        }
    }
    for (u32 cap : {4040u, 4096u, 16320u})
    for (u32 n = 0; n <= 17; ++n)
    for (u32 len : {0u, 1u, 64u, 1500u, cap - 1, cap, cap + 1, cap * 2, 65535u})
    for (u32 header : {0u, 42u, 54u, len})
    for (int mode = 0; mode < 4; ++mode) {
        if (header > len) continue;
        macb m{cap};
        sk_buff s{len, n, {}};
        unsigned bytes = len;
        for (unsigned j = 0; j < n; ++j)
            bytes += (s.frags[j] = j % 3 ? len + j : 0);
        if (mode & 1) bytes = std::max(bytes, 60u) + 4;
        unsigned want = original::tx_parts(&m, &s, mode & 1, mode & 2, header, bytes);
        for (unsigned free = 0; free <= want + 3; ++free) {
            CHECK(fits(&m, &s, mode & 1, mode & 2, header, bytes, free) == (free >= want));
            ++eth;
        }
    }
    for (u32 version : {0x96u, 0x100u, 0x110u})
    for (u32 mtk : {0u, 1u})
    for (u32 packet = 1; packet <= 1024; ++packet)
    for (u32 spans : {1u, 2u, 16u})
    for (u32 len : {0u, 1u, 31 * packet - 1, 31 * packet, 31 * packet + 1, 65536u, 999983u}) {
        xhci_hcd h{version, mtk};
        urb u{0, packet};
        Bulk td(&h, &u, len, spans);
        for (u32 j = 0, off = 0; j < spans; ++j) {
            u32 chunk = len * (j + 1) / spans - off;
            for (bool more : {false, true}) {
                CHECK(td.remaining(off, chunk, more) ==
                      original::xhci_td_remainder(&h, off, chunk, len, &u, more));
                ++usb;
            }
            off += chunk;
        }
    }
    std::printf("QUEUE_PASS ethernet=%u usb=%u memory=%u\n", eth, usb, mem);
}
enum Task { TX, PRESSURE, MULTI, MEM };
template<Task t, bool candidate> static __attribute__((noinline)) u32 run(Request &r) {
    if constexpr (t == TX || t == PRESSURE) {
        unsigned slots = t == TX ? r.slots : r.slots % 6;
        if constexpr (candidate)
            return fits(&r.nic, &r.frame, false, false, 0, r.bytes, slots);
        return original::tx_parts(&r.nic, &r.frame, false, false, 0, r.bytes) <= slots;
    } else if constexpr (t == MEM) {
        if constexpr (candidate) return group(r.page.count, r.cls.objs_per_zspage);
        return original::get_fullness_group(&r.cls, &r.page);
    } else {
        constexpr unsigned count = 16;
        u32 len = count * r.chunk, total = 0;
        Bulk td(&r.host, &r.pipe, len, count);
        for (u32 i = 0; i < count; ++i) {
            u32 off = i * r.chunk;
            bool more = i + 1 < count;
            total += candidate ? td.remaining(off, r.chunk, more) :
                original::xhci_td_remainder(&r.host, off, r.chunk, len, &r.pipe, more);
        }
        return total;
    }
}
template<Task t> static void pairs(Requests &inputs, const char *label) {
    using Clock = std::chrono::steady_clock;
    u64 expected = 0;
    for (int k = -2; k < 16; ++k) {
        long long ns[2]{};
        for (unsigned step = 0; step < 2; ++step) {
            unsigned arm = step ^ ((k + 2) & 1);
            auto fn = arm ? run<t, true> : run<t, false>;
            u64 sum = 0;
            auto start = Clock::now();
            for (unsigned n = 0; n < 4096; ++n)
                for (auto &r : inputs) sum += fn(r);
            ns[arm] = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
            if (k == -2 && !step) expected = sum;
            CHECK(expected == sum && ns[arm] > 0);
        }
        if (k >= 0) std::printf("%s %d %lld %lld %llu\n", label, k, ns[0], ns[1],
                                (unsigned long long)expected);
    }
}
int main(int argc, char **argv) {
    if (argc == 1) { validate(); return 0; }
    if (argc != 2 || std::string_view(argv[1]) != "--bench") return 64;
    auto inputs = fixture();
    pairs<TX>(inputs, "tx");
    pairs<PRESSURE>(inputs, "pressure");
    pairs<MULTI>(inputs, "multi");
    pairs<MEM>(inputs, "groups");
}
