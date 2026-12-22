// Read-only check of the 500 GB MacBookPro11,1 layout used for this deployment.
// Inputs are 34 leading and 33 trailing sectors, never a device or a disk writer.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <zlib.h>

namespace {
using Byte = unsigned char;
using Table = std::array<Byte, 128 * 128>;
constexpr uint64_t last = 976773167, apfs = 503838720, linuxStart = 781459456;
void require(bool value, const char *why) {
    if (!value) throw std::runtime_error(why);
}
uint64_t le(const Byte *p, int n = 8) {
    uint64_t result = 0;
    while (n) result = (result << 8) | p[--n];
    return result;
}
struct Map {
    std::array<Byte, 512> mbr{};
    std::array<Byte, 16> guid{};
    Table table{};
    const Byte *entry(unsigned index) const { return table.data() + 128 * (index - 1); }
    uint64_t begin(unsigned index) const { return le(entry(index) + 32); }
    uint64_t end(unsigned index) const { return le(entry(index) + 40); }
    bool empty(unsigned i) const {
        return std::all_of(entry(i), entry(i)+16, [](Byte b){return !b;});
    }
    Map(const char *first, const char *second) {
        for (bool primary : {true, false}) {
            std::ifstream f(primary ? first : second, std::ios::binary);
            std::array<Byte, 512> h{};
            Table t{};
            auto read = [&](auto &b){f.read(reinterpret_cast<char*>(b.data()), b.size());};
            if (primary) read(mbr); else read(t);
            read(h);
            if (primary) read(t);
            require(f.good() && f.peek() == EOF, "wrong backup length");
            auto p = h.data();
            require(!memcmp(p, "EFI PART", 8) && le(p+12,4) == 92, "GPT signature or header size");
            auto crc = le(p+16,4);
            std::fill(p+16, p+20, 0);
            require(crc32(0,p,92)==crc, "GPT header CRC");
            require(le(p+24)==(primary ? 1 : last) && le(p+32)==(primary ? last : 1) &&
                    le(p+40)==34 && le(p+48)==last-33 && le(p+72)==(primary ? 2 : last-32) &&
                    le(p+80,4)==128 && le(p+84,4)==128, "unexpected disk geometry");
            require(crc32(0,t.data(),t.size())==le(p+88,4), "GPT array CRC");
            if (primary) {
                std::copy_n(p+56,16,guid.begin());
                table=t;
            } else require(t==table && std::equal(guid.begin(),guid.end(),p+56), "GPT copies differ");
        }
        require(mbr[450]==0xee && le(mbr.data()+510,2)==0xaa55, "protective MBR");
        require(begin(1)==2048 && end(1)==206847 && begin(2)==206848 && end(2)==239615 &&
                begin(3)==239616 && end(3)==apfs-1 && begin(4)==apfs, "unexpected existing layout");
        uint64_t prev = 33;
        for(unsigned i=1;i<=128;++i) if(!empty(i)) {
            require(i<=6 && begin(i)>prev && end(i)>=begin(i) && end(i)<=last-33, "overlap or range");
            prev=end(i);
        }
    }
};
}

int main(int argc, char **argv) try {
    require(argc==3 || argc==5, "check-map before-head before-tail [after-head after-tail]");
    Map a(argv[1],argv[2]);
    require(a.end(4)==976773127 && a.empty(5) && a.empty(6), "unexpected baseline");
    std::cout << "Original GPT checksums, geometry and copies passed\n";
    if(argc==3) return 0;
    Map b(argv[3],argv[4]);
    require(a.guid==b.guid && a.mbr==b.mbr, "disk ID or MBR changed");
    require(!memcmp(a.entry(1),b.entry(1),384), "EFI or Windows entry changed");
    require(!memcmp(a.entry(4),b.entry(4),40) && b.end(4)==linuxStart-1, "APFS identity or extent");
    const Byte linuxType[]={0xaf,0x3d,0xc6,0x0f,0x83,0x84,0x72,0x47,0x8e,0x79,0x3d,0x69,0xd8,0x47,0x7d,0xe4};
    const Byte bootType[]={0x74,0x6f,0x6f,0x42,0,0,0xaa,0x11,0xaa,0x11,0,0x30,0x65,0x43,0xec,0xac};
    require(!memcmp(b.entry(5),linuxType,16) && b.begin(5)==linuxStart &&
            b.end(5)-b.begin(5)+1>=195000000, "unexpected Linux partition");
    if(!b.empty(6)) require(!memcmp(b.entry(6),bootType,16) &&
            b.end(6)-b.begin(6)+1==262144, "unexpected Apple booter");
    std::cout << "Both GPT copies pass. Protective MBR, EFI and Windows entries unchanged.\n"
              << "Linux offset " << b.begin(5)*512 << " bytes, capacity " << (b.end(5)-b.begin(5)+1)*512 << " bytes\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
