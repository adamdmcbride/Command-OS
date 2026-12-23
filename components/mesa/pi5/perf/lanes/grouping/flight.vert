// SPDX-License-Identifier: MIT
#version 450
layout(location=0) flat out uint id;
void main() {
    const vec2 pos[3] = vec2[3](vec2(-1,-1), vec2(3,-1), vec2(-1,3));
    gl_Position = vec4(pos[gl_VertexIndex], 0, 1);
    id = uint(gl_InstanceIndex);
}
