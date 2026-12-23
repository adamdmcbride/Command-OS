// SPDX-License-Identifier: MIT
// Standalone little-endian oracle for every observed word in five transfer pairs.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using Bytes = std::vector<unsigned char>;
static constexpr size_t stride=65536;
static Bytes expected() {
    Bytes out;
    out.reserve(10*stride);
    uint32_t round=0;
    for(unsigned pair=0;pair<5;pair++){
        for(uint32_t inversion : {0u,0xffffffffu}){
            uint32_t lane=0;
            for(unsigned j=0;j<16384;j++){
                uint32_t v=(round^0xa5000000u)^inversion^lane;
                for(int shift=0;shift<32;shift+=8) out.push_back(static_cast<unsigned char>(v>>shift));
                lane+=0x9e3779b1u;
            }
        }
        round+=0x045d9f3bu;
    }
    return out;
}
static bool exact(const Bytes& reference,const Bytes& got,bool explain=false){
    if(got.size()!=reference.size()) return false;
    if(!std::memcmp(reference.data(),got.data(),got.size())) return true;
    if(explain) for(size_t i=0;i<got.size();i++) if(reference[i]!=got[i]){
        std::fprintf(stderr,"HOST_READ_REJECT step=%zu word=%zu byte=%zu\n",
                     1+i/stride,(i%stride)/4,i%4);
        break;
    }
    return false;
}
int main(int argc,char **argv){
    if(argc!=2) return 64;
    const Bytes oracle=expected();
    if(oracle.size()!=655360) return 2;
    if(!std::strcmp(argv[1],"--expected"))
        return std::fwrite(oracle.data(),1,oracle.size(),stdout)==oracle.size() && !std::fflush(stdout)?0:3;
    if(!std::strcmp(argv[1],"--test")){
        Bytes x=oracle;
        if(!exact(oracle,x)) return 4;
        unsigned refusals=0;
        for(unsigned step=0;step<10;step++){
            for(size_t i=0;i<stride;i+=4096) for(size_t edge:{0u,4095u}){
                auto &b=x[step*stride+i+edge];
                b^=0x80;
                if(exact(oracle,x)) return 4;
                ++refusals;
                b^=0x80;
            }
            std::memcpy(x.data()+step*stride,oracle.data()+((step+1)%10)*stride,stride);
            if(exact(oracle,x)) return 4;
            ++refusals;
            x=oracle;
        }
        x.push_back(0);
        if(exact(oracle,x)) return 4;
        x.resize(oracle.size()-1);
        if(exact(oracle,x)) return 4;
        std::printf("HOST_READ_TEST refused=%u\n",refusals+2);
        return refusals==330?0:4;
    }
    auto *f=std::fopen(argv[1],"rb");
    if(!f) return 5;
    Bytes got(oracle.size()+1);
    got.resize(std::fread(got.data(),1,got.size(),f));
    bool eof=std::feof(f) && !std::ferror(f);
    if(std::fclose(f) || !eof || !exact(oracle,got,true)) return 6;
    std::puts("HOST_READ_PASS copies=10 words=163840 bytes=655360");
}
