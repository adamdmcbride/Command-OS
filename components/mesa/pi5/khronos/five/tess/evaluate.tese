// SPDX-License-Identifier: MIT
#version 450
layout(triangles, equal_spacing, ccw) in;
layout(set=0, binding=0, std430) buffer Sink { coherent uint word[]; };
void main() {
    uint i = gl_TessCoord.y > .5 ? 1u : gl_TessCoord.z > .5 ? 2u : 0u;
    atomicAdd(word[8u+i], 1u);
    word[16u+i] = 124u+i;
    vec4 pos = gl_in[0].gl_Position;
#ifdef CONSUME
    memoryBarrierBuffer();
    pos.y += float(word[16u+i] & 1u);
#endif
    gl_Position = pos + vec4(i == 1u ? 3. : -1., i == 2u ? 3. : -1., 0., 0.);
}
