// SPDX-License-Identifier: GPL-2.0
// Exercise wrap-around and nonuniform chunks omitted from the timing fixtures.
static void edges() {
    u32 state = 0x8451a71u;
    auto next = [&] { state = state * 1664525u + 1013904223u; return state >> 5; };
    unsigned fast = 0, rejected = 0, near = 0, usb = 0;
    for (unsigned i = 0; i < 65536; ++i) {
        macb bp{std::array<u32, 3>{4040, 4096, 16320}[next() % 3]};
        const bool fcs = next() % 4 == 0, lso = !fcs && next() % 2;
        unsigned header = lso ? 20 + next() % 110 : 0;
        sk_buff skb{header + next() % 65536, next() % 18, {}};
        u32 len = skb.head;
        for (unsigned f = 0; f < skb.nr_frags; ++f)
            len += (skb.frags[f] = f % 3 == 0 ? next() % 2 : next() % 65536);
        if (fcs) len = std::max(60u, len) + 4;
        unsigned need = original::tx_parts(&bp, &skb, fcs, lso, header, len);
        unsigned mask = (1u << (4 + next() % 7)) - 1;
        unsigned head = next() & mask;
        for (unsigned gap : {0u, 7u, 8u, 9u, need - 1, need, need + 1, mask}) {
            unsigned tail = (head + 1 + gap) & mask;
            unsigned space = (tail - head - 1) & mask;
            bool enough = fits(&bp, &skb, fcs, lso, header, len, space);
            CHECK(enough == (need <= space));
            near += space < 8;
            rejected += !enough;
            unsigned extra = fcs ? 0 : skb.nr_frags + unsigned(lso);
            fast += fcs || (!lso && !skb.nr_frags) ||
                    (space >= 8 && space > extra && u64(space - extra) * bp.max_tx_length >= len);
        }
        xhci_hcd h{0x110, 0};
        urb pipe{0, 1 + next() % 1024};
        unsigned bytes = 1 + next() % (1u << 20);
        // One estimated TRB can split, many estimated TRBs can collapse.
        unsigned trbs = 1 + next() % 32;
        Bulk td(&h, &pipe, bytes, trbs);
        CHECK(td.state.maxp == 0);
        for (unsigned off = 0; off < bytes;) {
            unsigned chunk = std::min(bytes - off, 1 + next() % 65536);
            bool more = off + chunk < bytes;
            auto want = original::xhci_td_remainder(&h, off, chunk, bytes, &pipe, more);
            CHECK(td.remaining(off, chunk, more) == want);
            CHECK(td.state.maxp == (more || off ? pipe.ep : 0));
            CHECK(changed::xhci_td_remainder(&h, off, chunk, bytes, &pipe, more) == want);
            ++usb;
            off += chunk;
        }
    }
    CHECK(fast && near && rejected && usb);
    std::printf("EDGE_PASS rings=524288 shortcut=%u near=%u rejected=%u irregular=%u\n",
                fast, near, rejected, usb);
}
