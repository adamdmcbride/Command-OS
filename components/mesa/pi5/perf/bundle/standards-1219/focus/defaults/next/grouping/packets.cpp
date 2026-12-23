// SPDX-License-Identifier: MIT
// Compare the complete V3D noop trace including every query helper.
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using Trace = std::vector<std::string>;
static Trace expected(bool candidate) {
    Trace result;
    for (unsigned op : {0, 1, 2}) {
        for (unsigned width : {15, 16, 17, 32, 64, 256}) {
            result.emplace_back("BEGIN op=" + std::to_string(op) + " width=" + std::to_string(width));
            const unsigned groups = candidate && op != 2 && width % 16 == 0 ? 16 : 1;
            const unsigned work = (width + 15) / 16;
            const unsigned batches = (width * groups + 15) / 16;
            // Zero encodes 16 groups and 256 invocations in the respective fields.
            const unsigned cfg3 = ((batches - 1) << 12) | ((groups % 16) << 8) | (width % 256);
            char main_job[160];
            const int n = std::snprintf(main_job, sizeof main_job,
                "SUBMIT groups=37,1,1 cfg3=%08x wg=%u per_sg=%u batches=%u cfg4=%u flags=1",
                cfg3, width % 256, groups, batches, 37 * work);
            if (n < 0 || unsigned(n) >= sizeof main_job) return {};
            for (int pair = 0; pair < 2; ++pair) {
                result.emplace_back(main_job);
                result.emplace_back("SUBMIT groups=1,1,1 cfg3=00000101 wg=1 per_sg=1 batches=1 cfg4=1 flags=1");
            }
        }
    }
    return result;
}
static bool valid(const Trace &want, const Trace &have) {
    return want.size() == 90 && want == have;
}
int main(int argc, char **argv) {
    if (argc != 5) return 2;
    int rejected = 0;
    for (int arm = 1; arm <= 4; ++arm) {
        std::ifstream file(argv[arm]);
        Trace rows;
        for (std::string row; std::getline(file, row);) {
            if (file.eof() || rows.size() >= 90) return 1;
            rows.push_back(row);
        }
        const bool candidate = arm == 2 || arm == 3;
        const auto want = expected(candidate);
        if (file.bad() || !file.eof() || !valid(want, rows)) {
            std::cerr << "trace mismatch " << argv[arm] << '\n';
            return 1;
        }
        if (valid(expected(!candidate), rows)) return 1;
        ++rejected;
        for (auto &row : rows) {
            row.back() ^= 1;
            if (valid(want, rows)) return 1;
            ++rejected;
            row.back() ^= 1;
        }
        rows.pop_back();
        if (valid(want, rows)) return 1;
        ++rejected;
    }
    std::cout << "PACKETS_PASS dispatches=144 helpers=144 rejected=" << rejected << '\n';
}
