// SPDX-License-Identifier: MIT
// Match pi-updates/benchmark/longer/generate.cpp arithmetic, with a common grid
// across eight group sizes and an independent workgroup/local-ID output.
#include <fstream>
#include <string>

int main() {
    constexpr unsigned chains[] = {1, 2, 2, 2, 2, 2}, unroll[] = {16, 8, 16, 32, 64, 4};
    for (unsigned mode = 0; mode < 6; ++mode) {
        const unsigned n = chains[mode], u = unroll[mode];
        std::ofstream s(std::to_string(mode) + ".comp");
        s << R"(#version 450
layout(local_size_x_id=0) in;
layout(set=0,binding=0,std430) buffer Out {
    uint padding[16];
    vec4 data[98304];
    uint tag[];
};
void main(){
    uint g=gl_GlobalInvocationID.x;
    bool even=(g&1u)==0u;
    float a=even ? 2.0 : 0.5;
    float b=even ? 0.5 : 2.0;
    vec4 bias=vec4(1,2,3,4)+float(g&7u);
)";
        for (unsigned i = 0; i < n; ++i)
            s << "    precise vec4 x" << i << "=vec4(1,2,3,4)+float(g*16u+" << 4*i << "u);\n";
        s << "    for(int t=0;t<" << 2048/n/u << ";t++){\n";
        for (unsigned k = 0; k < u; ++k)
            for (unsigned i = 0; i < n; ++i)
                s << "        x" << i << "=x" << i << "*" << (k%2 ? 'b' : 'a') << "+bias;\n";
        s << "    }\n";
        for (unsigned i = 0; i < n; ++i)
            s << "    data[" << i << "u*49152u+g]=x" << i << ";\n";
        s << "    tag[g]=(gl_WorkGroupID.x<<8)|gl_LocalInvocationIndex;\n}\n";
        s.close();
        if (!s)
            return 1;
    }
}
