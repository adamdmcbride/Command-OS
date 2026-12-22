// SPDX-License-Identifier: MIT
#version 450
void main() {
    gl_Position = vec4(float(gl_VertexIndex & 1),0.,0.,1.);
}
