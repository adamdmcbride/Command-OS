// SPDX-License-Identifier: MIT
// Compare complete no-device TFU job recordings for alternating copies.
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using Lines = std::vector<std::string>;
static bool verify(const Lines& lines, bool split) {
    if (lines.size() != (split ? 34 : 24) ||
        lines.front().rfind("DEVICE name=V3D 7.1", 0) != 0 ||
        lines.back() != "RECORD_ONLY imports=0 submits=0") return false;
    uint32_t address[2]{}, handle[2]{};
    for (unsigned i = 0; i < 2; ++i)
        if (lines[1+i] != "BUFFER " + std::to_string(i) + " bytes=65792 mask=1") return false;
    size_t pos = 3;
    for (unsigned step = 0; step < 10; ++step) {
        const unsigned src = step & 1, dst = 1 - src;
        std::ostringstream marker;
        marker << "COPY " << step << ' ' << src << ' ' << dst << (split ? " 65540" : " 65536");
        if (lines[pos++] != marker.str()) return false;
        for (unsigned part = 0; part <= unsigned(split); ++part) {
            const auto& line = lines[pos++];
            if (pos == 5) {
                std::istringstream in(line);
                std::string tag;
                if (!(in >> tag >> handle[0] >> handle[1] >> address[0] >> address[1])) return false;
                if (!handle[0] || !handle[1] || handle[0]==handle[1]) return false;
                for (auto a : address) if (!a || a%4096 || a>UINT32_MAX-65536) return false;
                uint64_t a=address[0], b=address[1];
                if (a < b+65792 && b < a+65792) return false;
            }
            const uint32_t offset = 65536 * part;
            std::ostringstream expected;
            expected << "TFU " << handle[src] << ' ' << handle[dst] << ' '
                     << address[src]+offset << ' ' << address[dst]+offset
                     << (part ? " 1 1 1 1 4 4" : " 256 64 256 256 4 4");
            if (line != expected.str()) return false;
        }
    }
    return pos+1 == lines.size();
}
int main(int argc, char** argv) {
    if (argc != 3) return 2;
    size_t refused = 0;
    for(unsigned mode=0; mode<2; ++mode) {
        std::ifstream file(argv[1+mode]);
        Lines lines;
        for(std::string row;std::getline(file,row);) lines.push_back(row);
        if (!file.eof() || file.bad() || !verify(lines,mode) || verify(lines,!mode)) return 1;
        ++refused;
        for(size_t i=0;i<lines.size();++i) {
            auto bad = lines;
            bad.erase(bad.begin()+i);
            if (verify(bad,mode)) return 1;
            bad = lines;
            bad.insert(bad.begin()+i,lines[i]);
            if (verify(bad,mode)) return 1;
            refused += 2;
            if(lines[i].rfind("TFU ",0)) continue;
            for(size_t p=lines[i].find(' ');p!=std::string::npos;p=lines[i].find(' ',p+1)) {
                bad=lines;
                bad[i][p+1] = bad[i][p+1]=='9' ? '8' : '9';
                if (verify(bad,mode)) return 1;
                ++refused;
            }
        }
    }
    std::cout << "TFU_PASS target=10 split=20 rejected=" << refused << '\n';
}
