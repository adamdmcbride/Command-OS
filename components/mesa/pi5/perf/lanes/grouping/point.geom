// SPDX-License-Identifier: MIT
#version 450
layout(points) in;
layout(points, max_vertices=1) out;
layout(set=0,binding=0,std430) buffer Data { uint count; uint values[]; } outbuf;
void main() {
    gl_Position = gl_in[0].gl_Position;
    atomicAdd(outbuf.count, 1u);
    outbuf.values[gl_PrimitiveIDIn + 128] = uint(gl_PrimitiveIDIn) + 101u;
    EmitVertex();
    EndPrimitive();
}
