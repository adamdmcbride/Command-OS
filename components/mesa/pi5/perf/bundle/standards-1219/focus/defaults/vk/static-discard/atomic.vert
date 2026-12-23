#version 450
layout(set=0,binding=0,std430) buffer Data { uint count; uint values[]; } outbuf;
void main() {
    gl_Position = vec4(float(gl_VertexIndex & 1) * .5,0,0,1);
    gl_PointSize = 1.0;
    atomicAdd(outbuf.count, 1u);
    outbuf.values[gl_VertexIndex] = uint(gl_VertexIndex) + 403u;
}
