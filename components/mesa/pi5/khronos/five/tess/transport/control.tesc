// SPDX-License-Identifier: MIT
#version 450
layout(vertices=1) out;
layout(location=0) in uvec4 from_vertex[][15];
layout(location=0) out uvec4 to_eval[][15];
in gl_PerVertex { vec4 gl_Position; } gl_in[];
out gl_PerVertex { vec4 gl_Position; } gl_out[];
layout(set=0, binding=0, std430) buffer Sink { uint word[]; };
void main() {
    atomicAdd(word[11],1u);
    gl_out[gl_InvocationID].gl_Position = gl_in[0].gl_Position;
    for (uint j=0; j<15; ++j) {
        uint src = j;
#ifdef REVERSE
        src = 14u-j;
#endif
#ifdef INJECT_SWAP
        if (j<2) src = 1u-j;
#endif
        to_eval[gl_InvocationID][j] = from_vertex[0][src] ^ uvec4(0x35790000u+j);
    }
    gl_TessLevelOuter[0]=gl_TessLevelOuter[1]=gl_TessLevelOuter[2]=1.;
    gl_TessLevelInner[0]=1.;
}
