// SPDX-License-Identifier: MIT
#version 450
layout(triangles, equal_spacing, ccw) in;
layout(location=0) in uvec4 to_eval[][15];
in gl_PerVertex { vec4 gl_Position; } gl_in[];
out gl_PerVertex { vec4 gl_Position; };
layout(set=0, binding=0, std430) buffer Sink { uint word[]; };
void main() {
    uint i = gl_TessCoord.y > .5 ? 1u : gl_TessCoord.z > .5 ? 2u : 0u;
    uint base = 16u + 64u*i;
    if (atomicAdd(word[8u+i],1u)==0u) {
        for (uint j=0; j<15; ++j)
            for (uint k=0; k<4; ++k)
                word[base+4u*j+k] = to_eval[0][j][k] + i*1024u;
        for (uint k=0; k<4; ++k)
            word[base+60u+k] = uint(gl_in[0].gl_Position[k]);
    }
    gl_Position = vec4(i==1u ? 3. : -1.,i==2u ? 3. : -1.,0.,1.);
}
