// SPDX-License-Identifier: MIT
// CPU-only unit test. Every emitted stream identifies itself as synthetic.
#include "fence_window.h"
#include <cassert>
#include <cstdlib>
#include <thread>
using namespace command_fence;
int main(int argc, char **argv) {
    assert(argc==2);
    const unsigned depth=std::atoi(argv[1]);
    assert(depth==2 || depth==3);
    assert(active==other);
    {
        Scope a(frame);
        std::thread child([](){assert(active==other); Scope s(transfer); assert(active==transfer);});
        child.join();
        assert(active==frame);
    }
    assert(active==other);
    std::puts("SYNTHETIC FENCE FIXTURE\nGRAPH_SWAP mode=0 images=4 width=640 height=360\nQ_READY x11 640x360 lean");
    std::puts("Q_START active fixture V3DV Mesa Mesa 27.0.0-devel (git-5040b58efe) vsync=0 cap=0 size=(640, 360) scale=1.0 taa=false");
    for (unsigned k=1;k<=3;k++) {
        Waits w;
        for (int i=0;i<512;i++) {
            Scope frame_call(frame);
            w.probe(1,2,true);
            if (i%2==0) w.blocked(55,155);
            w.reset(6,7,true);
            if (i%32==0) {
                Scope transfer_call(transfer);
                w.probe(2,3,true);
                w.blocked(100,300);
                w.reset(9,11,true);
            }
            assert(active==frame);
        }
        assert(active==other);
        w.emit(1,1000000*k,depth);
        std::printf("GRAPH_WSI thread=1 end_us=%u interval_us=999999 failures=0 acquire=512/1024/2"
                    " fence=272/28800/200 submit=1024/3072/3 present=512/1024/2 queue_lock=1536/1536/1\n",1000000*k);
    }
    std::puts("Q_MEASURE n=1535 draws=1536 fps=511.7 p99us=2200 worstus=2400 over=0 hidden=0 taa=false missed=0 uncapped=true native=true calls=1536 throughput=true");
    Waits invalid;
    invalid.probe(1,2,false);
    invalid.reset(2,3,false);
    assert(invalid.errors==2 && invalid.rows[other].probes==1);
}
