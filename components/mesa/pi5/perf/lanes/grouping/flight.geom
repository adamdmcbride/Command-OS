// SPDX-License-Identifier: MIT
#version 450
layout(triangles) in;
layout(triangle_strip, max_vertices=3) out;
layout(location=0) flat in uint source_id[];
layout(location=0) flat out uint id;
void main() {
    for (int i = 0; i < 3; ++i) {
        gl_Position = gl_in[i].gl_Position;
        id = source_id[i];
        EmitVertex();
    }
    EndPrimitive();
}
