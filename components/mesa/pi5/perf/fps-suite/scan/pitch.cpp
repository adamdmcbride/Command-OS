// SPDX-License-Identifier: GPL-2.0-only
// Include both helpers directly from the patched kernel for layout replay.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
using u32=uint32_t;
using u64=uint64_t;
constexpr u32 SCALER6_PTR2_PITCH_MASK=(1u<<17)-1;
constexpr u32 FIELD_MAX(u32 mask){return mask;}
constexpr u32 DIV_ROUND_UP(u32 n,u32 d){return n/d+(n%d!=0);}
#include "model.inc"

static unsigned checks;
static void expect(bool ok){
    if(!ok) std::abort();
    ++checks;
}
// Independent 4-byte pixel Mesa layout. The page cache has eight
// 4096-byte pages. Four UIF blocks form a 1024-byte column row.
static u32 display_lines(u32 h){
    u32 rows=(h+7)/8;
    {
        const auto rem=rows%32;
        if(rem>26)rows+=32-rem;
        else if(rows>=32 && rem!=0 && rem<6)rows+=6-rem;
    }
    return rows%32?8*rows:0;
}
static u32 admitted(u32 h,u32 stride,int mode){
    u32 lines=vc6_uif_column_lines(h);
    return lines?vc6_uif_checked_pitch(lines,stride,mode):0;
}
int main(){
    unsigned blocked=0,too_wide=0;
    for(u32 h=1;h<=16384;h++){
        const u32 lines=display_lines(h);
        expect(lines==vc6_uif_column_lines(h));
        if(!lines)blocked++;
        else if(lines>1023)too_wide++;
        for(u32 pitch:{128u,5120u,7680u,15360u,65536u,131071u,131072u,UINT32_MAX}){
            const u64 choices[]={lines,lines/8,pitch,u64(lines)*128};
            for(int mode=0;mode<4;mode++){
                const u64 p=choices[mode];
                expect(admitted(h,pitch,mode)==(lines && p<(1u<<17)?p:0));
            }
        }
    }
    for(int m:{-1,4,5,std::numeric_limits<int>::max(),std::numeric_limits<int>::min()})
        expect(!admitted(1080,7680,m));
    expect(!vc6_uif_checked_pitch(1080,0,2));
    expect(!vc6_uif_checked_pitch(0x2000001u,7680,3));
    expect(vc6_uif_checked_pitch(1023,7680,3)==130944);
    expect(!vc6_uif_checked_pitch(1024,7680,3));
    expect(admitted(1080,7680,0)==1080);
    expect(admitted(1080,7680,1)==135);
    expect(admitted(1080,7680,2)==7680);
    expect(!admitted(1080,7680,3));
    for(u32 h:{720u,1080u,2160u}){
        u32 pitch=h==720?5120:h==1080?7680:15360;
        std::printf("height=%u lines=%u stride=%u m0=%u m1=%u m2=%u m3=%u\n",h,
            display_lines(h),pitch,admitted(h,pitch,0),admitted(h,pitch,1),
            admitted(h,pitch,2),admitted(h,pitch,3));
    }
    std::printf("PITCH_PASS checks=%u xor_heights=%u mode3_overflows=%u\n",checks,blocked,too_wide);
}
