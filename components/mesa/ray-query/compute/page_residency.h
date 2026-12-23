// SPDX-License-Identifier: MIT
#pragma once
#include <utility>
namespace page_layout {
// One reference per page, including multiple sampler groups using one bank.
// Acquire survivors before dropping old references so the sole owner of an
// unchanged page never has to reconstruct it. Release dead pages before any
// new GPU allocations, particularly on shared-memory devices.
template<class Banks, class Keys, class Drop>
bool replace_pages(Banks &banks, Keys &resident, Keys next, Drop drop) {
    bool all = true;
    for (const auto &key : next) {
        auto &bank = banks[key];
        if (!bank.view) all = false;
        ++bank.users;
    }
    for (const auto &key : resident) {
        auto it = banks.find(key);
        if (it != banks.end() && !--it->second.users) {
            drop(it->second);
            banks.erase(it);
        }
    }
    resident = std::move(next);
    return all;
}
} // namespace page_layout
