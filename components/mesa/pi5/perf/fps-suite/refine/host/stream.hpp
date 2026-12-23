// SPDX-License-Identifier: MIT
#pragma once
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <sys/mman.h>

namespace stream {
// Only fresh private anonymous mappings. Do not populate sparse allocations.
// On refusal the caller still owns the mapping and can fault it normally.
inline int prepare(void *base, size_t size) noexcept {
    if (!base || !size) return EINVAL;
#ifdef MADV_POPULATE_WRITE
    return madvise(base,size,MADV_POPULATE_WRITE)==0 ? 0 : errno;
#else
    return ENOTSUP;
#endif
}

// This loop is for dense u64 streams. Check the tail without rounding the
// address past the input. Never use it for the random access path.
inline uint64_t read(const uint64_t *data, size_t n) noexcept {
    constexpr size_t ahead=256;
    uint64_t sum=0;
    size_t i=0;
    for(;n-i>ahead;i+=16) {
        __builtin_prefetch(data+i+ahead,0,1);
        __builtin_prefetch(data+i+ahead-8,0,1);
        for(size_t j=0;j<16;j++)sum+=data[i+j];
    }
    for(;i<n;i++)sum+=data[i];
    return sum;
}
}
