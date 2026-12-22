// Generate a divergent version of the existing subgrp probe. Each lane
// compares both branches against constants computed here, on the CPU.
// A mismatch makes the host's existing quad-all check fail unconditionally.
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

static uint32_t repeat(uint32_t value, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        value = (value ^ (value >> 7)) + i + 19;
    return value;
}

static void emit(uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        std::cout << "x = (x ^ (x >> 7u)) + " << i + 19 << "u;\n";
}

int main() {
    std::ifstream base("tools/shaders/subgrp.comp");
    std::string shader((std::istreambuf_iterator<char>(base)), {});
    auto end = shader.rfind('}');
    if (end == std::string::npos)
        return 1;
    std::cout << shader.substr(0, end) << "uint lane = i & 7u; uint x = lane + 1001u;\n"
              << "if ((lane & 1u) == 0u) {\n";
    emit(800);
    std::cout << "if ((lane & 2u) == 0u) {\n";
    emit(800);
    std::cout << "} else {\n";
    emit(900);
    std::cout << "}\n";
    emit(700);
    std::cout << "} else {\n";
    emit(750);
    std::cout << "}\n";
    for (uint32_t lane = 0; lane < 8; ++lane) {
        uint32_t x = lane + 1001;
        x = (lane & 1) ? repeat(x, 750) : repeat(repeat(repeat(x, 800), (lane & 2) ? 900 : 800), 700);
        std::cout << "if (lane == " << lane << "u && x != " << x << "u) o[i*8u+5u] = 2u;\n";
    }
    std::cout << "}\n";
    return !std::cout.good();
}
