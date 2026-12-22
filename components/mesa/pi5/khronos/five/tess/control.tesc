// SPDX-License-Identifier: MIT
#version 450
layout(vertices=1) out;
layout(set=0, binding=0, std430) buffer Sink { uint word[]; };
void main() {
    uint prior = atomicAdd(word[11], 1u);
    word[19] = 127u;
    vec4 pos = gl_in[0].gl_Position;
#ifdef CONSUME
    pos.x += float(prior & 1u);
#endif
    gl_out[gl_InvocationID].gl_Position = pos;
    gl_TessLevelOuter[0] = gl_TessLevelOuter[1] = gl_TessLevelOuter[2] = 1.;
    gl_TessLevelInner[0] = 1.;
}
