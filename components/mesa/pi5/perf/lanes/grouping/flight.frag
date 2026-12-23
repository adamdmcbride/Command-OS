// SPDX-License-Identifier: MIT
#version 450
layout(location=0) flat in uint id;
layout(std430,set=0,binding=0) buffer Data { uint words[]; };
void main() {
    uint k = uint(gl_FragCoord.y) * 16u + uint(gl_FragCoord.x);
    atomicAdd(words[k], 1u);
    atomicOr(words[256u+k], 1u << id);
}
