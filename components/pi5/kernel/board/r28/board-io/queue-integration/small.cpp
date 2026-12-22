// SPDX-License-Identifier: GPL-2.0
// Second distribution for the same extracted helpers. Build with the
// request loop's USB count set to r.slots, then append this entry point.
int main() {
    Requests rows{};
    unsigned i = 0;
    for (auto &r : rows) {
        r.nic = {16320};
        r.bytes = r.frame.head = 64 + (i * 233 % 1437);
        r.slots = (i * 73) & 127;
        r.host = {0x110, 0};
        r.pipe = {0, 1u << (6 + i % 5)};
        r.chunk = 512 + (i * 197 % 30000);
        r.cls.objs_per_zspage = 2 + (i * 71 % 127);
        r.page.count = i % 2 ? r.cls.objs_per_zspage : 0;
        ++i;
    }
    pairs<TX>(rows, "linear");
    pairs<MEM>(rows, "endpoints");
    // One TRB has no bytes left. Two TRBs have one non-final remainder.
    for (auto &r : rows) r.slots = 1;
    pairs<MULTI>(rows, "one");
    for (auto &r : rows) r.slots = 2;
    pairs<MULTI>(rows, "two");
    return 0;
}
