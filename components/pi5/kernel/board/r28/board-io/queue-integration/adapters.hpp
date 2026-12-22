// SPDX-License-Identifier: GPL-2.0
// Expose the extracted kernel functions to the previous queue comparison.
namespace changed {
#define BUILD_BUG_ON(x) static_assert(!(x))
#include "changed.inc"
#undef BUILD_BUG_ON
}
static bool fits(macb *m, sk_buff *s, bool fcs, bool lso, unsigned header,
                 unsigned bytes, unsigned space) {
    return changed::macb_tx_fits(m, s, fcs, lso, header, bytes, space);
}
struct Bulk {
    xhci_hcd *host;
    urb *u;
    u32 length;
    changed::xhci_bulk_packets state;
    Bulk(xhci_hcd *h, urb *p, u32 len, unsigned)
        : host(h), u(p), length(len), state{} {}
    u32 remaining(u32 off, u32 chunk, bool more) {
        return changed::xhci_td_remainder_cached(host, off, chunk, length, u, more, &state);
    }
};
static unsigned group(unsigned i, unsigned n) {
    size_class c{int(n), 0};
    zspage p{int(i)};
    return changed::get_fullness_group(&c, &p);
}
