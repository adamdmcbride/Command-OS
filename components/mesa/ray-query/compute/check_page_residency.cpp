// SPDX-License-Identifier: MIT
#include "page_residency.h"
#include <map>
#include <vector>
#include <cstdio>
#include <cstdlib>
struct Bank { unsigned view = 0, users = 0; };
using Key = std::vector<unsigned>;
using Pages = std::vector<Key>;
static void check(bool valid) { if (!valid) std::abort(); }
int main() {
    std::map<Key, Bank> banks;
    Pages a,b;
    unsigned creates = 0, frees = 0;
    auto refresh = [&](Pages &owner, Pages next) {
        bool reuse = page_layout::replace_pages(banks, owner, next, [&](Bank &bank) {
            check(bank.view && !bank.users);
            ++frees;
        });
        for (auto &key : owner) if (!banks[key].view) banks[key].view = ++creates;
        return reuse;
    };
    check(!refresh(a, {{1,2},{3}}));
    check(refresh(a, {{3},{1,2}}));
    check(creates == 2 && !frees);
    check(refresh(b, {{3},{3}}));
    check(!refresh(a, {{2,1},{3}})); // changed layer order
    check(creates == 3 && frees == 1 && banks[{3}].users == 3);
    check(!refresh(a, {{2,1},{4}})); // recycled view handle, fresh serial
    check(creates == 4 && frees == 1 && banks[{3}].users == 2);
    check(refresh(b, {}));
    check(frees == 2);
    check(refresh(a, {}));
    check(banks.empty() && creates == frees);
    std::puts("page residency passed");
}
