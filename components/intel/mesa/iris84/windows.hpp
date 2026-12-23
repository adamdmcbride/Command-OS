// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <limits>

// Count and stride are widened before multiplying. Only a single mapped
// byte range is ever converted to a host length or used in pointer math.
namespace iris84 {
using Size = std::uint64_t;
constexpr Size span = 16ull << 20;

constexpr bool extent(Size n, Size stride, Size &bytes) {
    if (!stride || !n || n > std::numeric_limits<Size>::max() / stride)
        return false;
    bytes = n * stride;
    return true;
}

template<class Visit>
bool windows(Size capacity, Size offset, Size count, Size stride, Visit visit) {
    static_assert(span <= PTRDIFF_MAX);
    Size bytes{};
    if (!extent(count, stride, bytes) || offset > capacity ||
        bytes > capacity - offset || stride > span)
        return false;
    Size first = 0;
    while (first != count) {
        Size length = count - first;
        if (length > span / stride)
            length = span / stride;
        const Size begin = offset + first * stride;
        if (!visit(begin, static_cast<std::size_t>(length * stride),
                   first, static_cast<std::size_t>(length)))
            return false;
        first += length;
    }
    return true;
}
} // namespace iris84
