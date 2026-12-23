// SPDX-License-Identifier: MIT
// Offline cross-check for the three adjacent records in a live observer log.
// No output files are created and no live device or network access is needed.
#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using std::string;
using std::string_view;
void require(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}
string read_file(const char *name, size_t limit) {
    std::ifstream f(name, std::ios::binary);
    require(bool(f), "cannot open input");
    string bytes(limit + 1, '\0');
    f.read(bytes.data(), bytes.size());
    require(f.eof() && !f.bad() && f.gcount() > 0, "empty, oversized or unreadable input");
    bytes.resize(size_t(f.gcount()));
    return bytes;
}
string encode(string_view raw) {
    constexpr char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    string out;
    out.reserve(4 * ((raw.size() + 2) / 3));
    unsigned window = 0, bits = 0;
    for (unsigned char c : raw) {
        window = (window << 8) | c;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            out.push_back(digits[(window >> bits) & 63]);
        }
    }
    if (bits) out.push_back(digits[(window << (6 - bits)) & 63]);
    while (out.size() % 4) out.push_back('=');
    return out;
}
bool matches(string_view log, const std::array<string,3>& records) {
    size_t i = 0;
    while (!log.empty()) {
        const auto end = log.find('\n');
        if (end == string_view::npos) return false;
        const auto line = log.substr(0, end);
        log.remove_prefix(end + 1);
        if (line.find_first_of("\r\0", 0, 2) != string_view::npos) return false;
        if (line.find("CHANNEL") == string_view::npos) {
            if (i == 1 || i == 2) return false;
            continue;
        }
        if (i >= records.size() || line != records[i]) return false;
        ++i;
    }
    return i == records.size();
}
}

int main(int argc, char **argv) try {
    require(argc == 7, "usage: channels rt|host log out err words.bin expected.bin");
    const string_view arm = argv[1];
    require(arm == "rt" || arm == "host", "unknown arm");
    const size_t n = arm == "rt" ? 7680 : 655360;
    const string log = read_file(argv[2], 4 * 1024 * 1024);
    const string out = read_file(argv[3], 32767), err = read_file(argv[4], 32767);
    for (auto s : {string_view(out), string_view(err)})
        require(s.back() == '\n' && s.find_first_of("\r\0", 0, 2) == string_view::npos, "invalid text");
    const string words = read_file(argv[5], n);
    require(words.size() == n && words == read_file(argv[6], n), "independent word comparison failed");
    const std::array<string,3> records{
        "CHANNEL out " + encode(out), "CHANNEL err " + encode(err),
        "CHANNEL words.bin " + encode(words)
    };
    require(matches(log, records), "missing, extra, reordered or mismatched transport records");
    std::cout << "CHANNEL_OK " << arm << " bytes=" << n << " encoded=" << 4*((n+2)/3) << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << "CHANNEL_REFUSED " << e.what() << '\n';
    return 1;
}
