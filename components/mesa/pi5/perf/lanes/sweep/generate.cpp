// SPDX-License-Identifier: MIT
// Generate Vulkan input only. No third-party executable or downloaded shader.
#include <array>
#include <cstdio>
#include <fstream>
#include <string>

int main() {
    constexpr unsigned widths[] = {1, 1, 1, 1, 2, 4}, chains[] = {1, 2, 4, 8, 2, 1};
    for (unsigned mode = 0; mode < 6; ++mode) {
        const unsigned w = widths[mode], c = chains[mode], n = w * c;
        std::string type = w == 1 ? "float" : "vec" + std::to_string(w);
        std::ofstream s(std::to_string(mode) + ".comp");
        s << R"(#version 450
layout(local_size_x_id=0) in;
layout(set=0,binding=0,std430) buffer Storage {uint value[];};
void main(){
    uint id=gl_GlobalInvocationID.x;
    float factor=uintBitsToFloat(value[0]);
    float base=uintBitsToFloat(value[1]);
)";
        for (unsigned j = 0; j < c; ++j) {
            s << "    precise " << type << " r" << j << "=" << type << "(float(id));\n"
              << "    " << type << " b" << j << "=" << type << "(";
            for (unsigned k = 0; k < w; ++k)
                s << (k ? "," : "") << "base+" << (j * w + k) << ".0";
            s << ");\n";
        }
        s << "    for(int i=0;i<16;++i){\n";
        for (unsigned pass = 0; pass < 64 / n; ++pass) {
            for (unsigned j = 0; j < c; ++j)
                s << "        r" << j << "=r" << j << "*factor+b" << j << ";\n";
        }
        s << "    }\n";
        for (unsigned j = 0; j < n; ++j) {
            s << "    value[16+" << j << "*49152+id]=floatBitsToUint(r" << j / w;
            if (w > 1)
                s << "[" << j % w << "]";
            s << ");\n";
        }
        s << R"(    value[16+8*49152+id]=(gl_WorkGroupID.x<<8)|gl_LocalInvocationIndex;
}
)";
        s.close();
        if (!s)
            return 1;
    }
}
