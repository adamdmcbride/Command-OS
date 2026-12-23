// SPDX-License-Identifier: MIT
#pragma once
#define VOTE_STAMPS 10
#include "roles.hpp"
#include <sstream>

namespace clear_observer {
using namespace reset78;
// Each snapshot is checked against the original thread's fdinfo. Only
// the V3D identity and TFU counter are retained.
inline std::optional<U> read_tfu(std::istream& file, U client) {
    std::optional<U> ns;
    U seen=0;
    bool v3d=false;
    for (std::string line;std::getline(file,line);) {
        std::istringstream fields(line);
        std::string key, value, units, extra;
        if(!(fields>>key)) continue;
        if(key!="drm-driver:" && key!="drm-client-id:" && key!="drm-engine-tfu:") continue;
        if(!(fields>>value)) return {};
        if(key=="drm-driver:") {
            if(v3d || value!="v3d" || (fields>>extra)) return {};
            v3d=true;
            continue;
        }
        U n=0;
        auto r=std::from_chars(value.data(),value.data()+value.size(),n);
        if(r.ec!=std::errc{} || r.ptr!=value.data()+value.size())return {};
        if(key=="drm-client-id:"){
            if(seen || !n || (fields>>extra))return {};
            seen=n;
        } else {
            if(ns || !(fields>>units) || units!="ns" || (fields>>extra))return {};
            ns=n;
        }
    }
    return (file.eof() && !file.bad() && v3d && seen && seen==client) ? ns : std::nullopt;
}
} // namespace clear_observer
