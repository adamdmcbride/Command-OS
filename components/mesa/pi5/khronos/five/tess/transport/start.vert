// SPDX-License-Identifier: MIT
#version 450
layout(set=0, binding=0, std430) readonly buffer Source { uint word[]; };
layout(location=0) out uvec4 from_vertex[15];
out gl_PerVertex { vec4 gl_Position; };
void main() {
    uint seed = word[12] ^ uint(gl_VertexIndex);
    for (uint j=0; j<15; ++j)
        from_vertex[j] = uvec4(0,1,2,3) + (seed + j*4u);
    gl_Position = vec4(float(seed & 255u), float((seed>>8)&255u), 2., 1.);
}
