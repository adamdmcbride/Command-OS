// SPDX-License-Identifier: MIT
// Independent CPU reference. Compile with -ffp-contract=off.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <array>
int main() {
    constexpr uint64_t basis=14695981039346656037ull;
    std::array<uint64_t,3> hashes{basis,basis,basis};
    std::array<unsigned,3> differences{};
    auto fract=[](float f){return f-std::floor(f);};
    for(unsigned frame=0;frame<200;frame++) {
        for(unsigned y=0;y<256;y++)for(unsigned x=0;x<256;x++){
            constexpr float ax=.06711056f,ay=.00583715f;
            float rx=float(x)*ax,ry=float(y)*ay;
            float sums[3]={rx+ry,std::fma(float(x),ax,ry),std::fma(float(y),ay,rx)};
            bool ref=false;
            for(int i=0;i<3;i++){
                bool visible=fract(52.9829189f*fract(sums[i]))<.25f*float(frame%5);
                if(i==0)ref=visible;
                if(visible!=ref)differences[i]++;
                hashes[i]^=visible?0xffff00ffu:0;
                hashes[i]*=1099511628211ull;
            }
        }
    }
    for(int i=0;i<3;i++)
        std::printf("reference=%d differences=%u hash=%016llx\n", i,differences[i],(unsigned long long)hashes[i]);
}
