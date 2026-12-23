// SPDX-License-Identifier: MIT
// Link to the patched C++ function. Verify the policy and replay the six
// submission streams, including query reset and availability dispatches.
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>

extern "C" uint32_t v3dv_full_wave_groups(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);

int main(int argc, char **argv) {
    if (argc != 2)
        return 1;
    unsigned tests = 0;
    for (unsigned n = 0; n <= 4096; ++n) {
        for (unsigned w : {1, 15, 16, 17, 31, 32, 33, 48, 63, 64, 65, 96, 128, 192, 256}) {
            for (unsigned t : {1, 2, 4}) {
                for (unsigned sz : {0, 1023, 1024, 4096}) {
                    for (unsigned selected = 1; selected <= 16; ++selected) {
                        const auto r = v3dv_full_wave_groups(selected, n, w, sz, t);
                        bool change = n && !(n % 12) && !(n % 16) && selected == 16 && t == 2 &&
                                      sz >= 1024 && w >= 16 && w <= 64 && !(w & (w - 1));
                        if (r != (change ? 12 : selected))
                            return 2;
                        ++tests;
                    }
                }
            }
        }
    }
    std::printf("POLICY_PASS %u\n", tests);
    const unsigned widths[] = {16, 32, 48, 64, 96, 128, 192, 256};
    const unsigned order[] = {0, 1, 7, 2, 6, 3, 5, 4};
    for (unsigned i = 0; i < 6; ++i) {
        for (std::string phase : {"fix", "wave", "wave2", "undo"}) {
            std::ifstream in(std::string(argv[1]) + "/" + phase + "." + std::to_string(i) + ".cfg");
            std::string row;
            const std::string meta =
                "SUBMIT groups=1,1,1 cfg3=00000101 wg=1 per_sg=1 batches=1 cfg4=1 flags=1";
            unsigned changes = 0;
            for (unsigned j = 0; j < 80; ++j) {
                unsigned w = widths[(order[j % 8] + j / 8 + 6) % 8];
                const unsigned sg = phase.find("wave") == 0 && (w == 16 || w == 32 || w == 64)
                                        ? 12 : 16;
                changes += sg == 12;
                unsigned batches = sg * w / 16;
                unsigned cfg = ((batches - 1) << 12) | (sg % 16 << 8) | (w % 256);
                char want[180];
                std::snprintf(want, sizeof want, "SUBMIT groups=%u,1,1 cfg3=%08x wg=%u per_sg=%u "
                             "batches=%u cfg4=3072 flags=0", 49152 / w, cfg, w % 256, sg, batches);
                if (j < 8 && (!std::getline(in, row) || row != meta))
                    return 3;
                if (!std::getline(in, row) || row != want) {
                    std::fprintf(stderr, "%s %u %u expected %s observed %s\n", phase.c_str(), i, j,
                                 want, row.c_str());
                    return 4;
                }
                if (j < 8 && (!std::getline(in, row) || row != meta))
                    return 5;
            }
            if (std::getline(in, row) || !in.eof() ||
                changes != (phase.find("wave") == 0 ? 30u : 0u))
                return 6;
        }
    }
    std::puts("REPLAY_PASS records=2304");
}
