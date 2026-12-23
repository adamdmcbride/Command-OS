// SPDX-License-Identifier: MIT
#include "store.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <climits>
static unsigned checks;
static void expect(const StoreJob &q,bool want) {
    ++checks;
    if (command_store_overlap(&q)!=want) std::abort();
}
int main(){
    StoreJob valid{71,10,2,1280,720,1,1,72,12,true,true,true,false,false,false,false};
    for(unsigned bits=0;bits<128;bits++) {
        StoreJob j=valid;
        j.color_only=bits&1;j.tiled=bits&2;j.cleared=bits&4;
        j.reload=bits&8;j.multisample=bits&16;j.feedback=bits&32;j.window=bits&64;
        expect(j,bits==7);
    }
    for(auto p:{&StoreJob::width,&StoreJob::height}) {
        for(unsigned i=0;i<=8192;i++){
            StoreJob j=valid;j.*p=i;
            expect(j,i>=512 && i<=4096);
        }
    }
    for(unsigned i=0;i<=200001;i++){
        StoreJob j=valid;j.geometry=i;
        expect(j,i>0 && i<=200000);
    }
    for(unsigned i=0;i<256;i++){
        StoreJob j=valid;j.version=i;expect(j,i==71);
        j=valid;j.revision=i;expect(j,i==10);
        j=valid;j.compatibility=i;expect(j,i==2);
        j=valid;j.layers=i;expect(j,i<=1);
        j=valid;j.draws=i;expect(j,i>0 && i<=64);
        j=valid;j.fragment=i;expect(j,i>0);
    }
    for(auto p:{&StoreJob::geometry,&StoreJob::width,&StoreJob::height,&StoreJob::layers,&StoreJob::draws}){
        StoreJob j=valid;j.*p=UINT_MAX;expect(j,false);
    }
    std::printf("STORE_PASS checks=%u\n",checks);
}
