// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

// Structural checks for prevalidated, single-entry corpus modules. This is
// not a replacement for spirv-val with the appropriate target environment.
struct Module {
  std::vector<uint32_t> words;
  std::string entry;
  uint32_t model = 0;
  bool resources = false;

  bool read(const char *path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    auto size = stream.tellg();
    if (!stream || size < 20 || size > std::numeric_limits<int>::max() || size % 4)
      return false;
    words.resize(size / 4);
    if (!stream.seekg(0).read(reinterpret_cast<char *>(words.data()), size)) return false;
    return parse();
  }

  bool parse() {
    entry.clear();
    resources = false;
    if (words.size() < 5 || words[0] != 0x07230203 || !words[3] || words[4]) return false;
    for (size_t i = 5; i < words.size();) {
      auto op = words[i] & 65535, count = words[i] >> 16;
      if (!count || count > words.size() - i) return false;
      if (op == 15) {  // OpEntryPoint
        if (count < 4 || !entry.empty()) return false;
        model = words[i+1];
        auto first = reinterpret_cast<const char *>(&words[i+3]);
        auto end = static_cast<const char *>(std::memchr(first, 0, (count-3)*4));
        if (!end || end == first) return false;
        entry.assign(first, end);
      }
      if (op == 59) {  // OpVariable
        if (count < 4) return false;
        switch (words[i+3]) {
          case 0: case 2: case 9: case 12:  // UniformConstant, Uniform, PushConstant, StorageBuffer
            resources = true;
        }
      }
      i += count;
    }
    return !entry.empty();
  }
};
