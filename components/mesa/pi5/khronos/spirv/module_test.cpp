// SPDX-License-Identifier: MIT
#include "module.hpp"
#include <cassert>
#include <cstdio>

int main() {
  Module file;
  file.words = {0x07230203,0x10000,0,4,0,(5u<<16)|15u,5,1,0x6e69616d,0};
  const auto original = file.words;
  assert(file.parse() && file.entry == "main" && file.model == 5 && !file.resources);
  for (size_t i=0; i < original.size(); ++i) {
    file.words.assign(original.begin(), original.begin()+i);
    assert(!file.parse());
  }
  for (auto word : {15u, (3u<<16)|15u, (4u<<16)|15u, (9u<<16)|15u}) {
    file.words = original;
    file.words[5] = word;
    assert(!file.parse());
  }
  file.words = original;
  file.words.insert(file.words.end(), original.begin()+5, original.end());
  assert(!file.parse());
  file.words = original;
  file.words.back() = 0x41414141;
  assert(!file.parse());
  file.words = original;
  file.words.insert(file.words.end(), {(4u<<16)|59u,1,2,12});
  assert(file.parse() && file.resources);
  file.words.push_back(0);
  assert(!file.parse());
  file.words = original;
  file.words.insert(file.words.end()-1, 32, 0x41414141);
  file.words[5] = (37u<<16)|15u;
  assert(file.parse() && file.entry.size() == 132);
  puts("MODULE_PASS");
}
