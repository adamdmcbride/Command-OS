// SPDX-License-Identifier: MIT
//! Generate independent GLSL fixtures for the private classifier.
use std::fs;
fn main() {
    for (name, expr) in [
        ("independent", "dst[i]=hit;"),
        ("carried", "carry += hit; dst[i]=carry;"),
        ("shifted", "dst[i ^ 1u]=hit;"),
        ("conditional", "if (hit==0u) dst[i]=hit;"),
        ("atomic", "atomicAdd(dst[i],hit);"),
        ("lane", "dst[i]=hit+gl_GlobalInvocationID.x;"),
    ] {
        let src = r#"#version 460
#extension GL_EXT_ray_query : require
layout(local_size_x=128) in;
layout(set=0,binding=0) uniform accelerationStructureEXT top;
layout(set=0,binding=1,std430) restrict readonly buffer A { vec4 src[]; };
layout(set=0,binding=2,std430) restrict buffer B { uint dst[]; };
void main() {
  uint carry=0u;
  for (uint i=gl_GlobalInvocationID.x; i<16777216u; i+=1024u) {
    rayQueryEXT rq;
    rayQueryInitializeEXT(rq,top,gl_RayFlagsOpaqueEXT,255u,src[i].xyz,0.0,vec3(0,0,-1),2.0);
    while(rayQueryProceedEXT(rq)) {}
    uint hit=rayQueryGetIntersectionTypeEXT(rq,true);
    BODY
  }
}
"#;
        let path = format!("{name}.comp");
        fs::write(&path, src.replace("BODY", expr)).unwrap();
    }
}
