// SPDX-License-Identifier: MIT
#pragma once
#include "reference.hpp"
#include <GLES3/gl3.h>
#include <cstdio>
#include <vector>

namespace arithmetic {
using namespace exact;
constexpr int width=128, height=128, count=width*height;
constexpr size_t guard=16;
using Words=std::vector<W>;

inline void generate(Words &src,Words &expected) {
    for(W i=0;i<count;++i) {
        const W p=i&1;
        const W m=(i<8 ? (i/2==0?0:i/2==1?1:i/2==2?u-2:u-1) :
                   ((i*2654435761u)>>9));
        const W x=(127+p)*u+m;
        const W y=(((i*1103515245u)>>9)+((96+(i%63))*u))^((i&2)<<30);
        const W q=sqrt_sig(Wide(u+m)<<(23+p));
        src.insert(src.end(),{x,y,i,0});
        expected.insert(expected.end(),{126*u+q,125*u+rounded(Wide(1)<<47,q),div_ref(x,y),i});
    }
}
inline bool valid(const Words &v,const Words &expect,bool log) {
    if(expect.size()!=4*count || v.size()!=expect.size()+2*guard) return false;
    for(size_t i=0;i<v.size();++i) {
        W want=(i<guard || i>=v.size()-guard) ? 0xa5a5a5a5u : expect[i-guard];
        if(v[i]!=want) {
            if(log) std::fprintf(stderr,"ARITH_HOLD offset=%zu want=%08x got=%08x\n",i,want,v[i]);
            return false;
        }
    }
    return true;
}
inline bool selftest() {
    Words data,expected,buf(guard,0xa5a5a5a5u);
    generate(data,expected);
    buf.insert(buf.end(),expected.begin(),expected.end());
    buf.resize(buf.size()+guard,0xa5a5a5a5u);
    if(!valid(buf,expected,false)) return false;
    for(auto i:{size_t(0),guard,guard+1,guard+2,guard+3,buf.size()-1}) {
        buf[i]^=1;
        if(valid(buf,expected,false)) return false;
        buf[i]^=1;
    }
    return true;
}
inline bool run() {
    const char* vs=R"(#version 300 es
    void main(){
        gl_Position=vec4(gl_VertexID==1?3.0:-1.0,gl_VertexID==2?3.0:-1.0,0.,1.);
    })";
    const char* fs=R"(#version 300 es
    precision highp float;
    precision highp int;
    uniform highp usampler2D input_bits;
    layout(location=0) out highp uvec4 output_bits;
    void main(){
        uvec4 a=texelFetch(input_bits,ivec2(gl_FragCoord.xy),0);
        float x=uintBitsToFloat(a.x);
        float y=uintBitsToFloat(a.y);
        output_bits=uvec4(floatBitsToUint(vec3(sqrt(x),inversesqrt(x),x/y)),a.z);
    })";
    auto prog=glCreateProgram();
    for (auto type:{GL_VERTEX_SHADER,GL_FRAGMENT_SHADER}) {
        auto shader=glCreateShader(type);
        glShaderSource(shader,1,type==GL_VERTEX_SHADER?&vs:&fs,nullptr);
        glCompileShader(shader);
        GLint ok=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if(!ok) return false;
        glAttachShader(prog,shader);glDeleteShader(shader);
    }
    glLinkProgram(prog);
    GLint linked=0;glGetProgramiv(prog,GL_LINK_STATUS,&linked);
    if(!linked) return false;
    glUseProgram(prog);
    Words src,expected;
    generate(src,expected);
    GLuint texture=0,color=0,fb=0;
    glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32UI,width,height,0,GL_RGBA_INTEGER,GL_UNSIGNED_INT,src.data());
    glGenRenderbuffers(1,&color);
    glBindRenderbuffer(GL_RENDERBUFFER,color);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA32UI,width,height);
    glGenFramebuffers(1,&fb);
    glBindFramebuffer(GL_FRAMEBUFFER,fb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,color);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) return false;
    glDisable(GL_SCISSOR_TEST);
    glDisableVertexAttribArray(0);
    glViewport(0,0,width,height);
    glDrawArrays(GL_TRIANGLES,0,3);
#ifndef COMPILER_INSPECTION_ONLY
    GLsync fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    if(!fence) return false;
    auto status=glClientWaitSync(fence,GL_SYNC_FLUSH_COMMANDS_BIT,1000000000ull);
    glDeleteSync(fence);
    if(status!=GL_ALREADY_SIGNALED && status!=GL_CONDITION_SATISFIED) return false;
    Words v(4*count+2*guard,0xa5a5a5a5u);
    glReadPixels(0,0,width,height,GL_RGBA_INTEGER,GL_UNSIGNED_INT,&v[guard]);
    if(glGetError()!=GL_NO_ERROR || !valid(v,expected,true)) return false;
    std::puts("ARITH_PASS pixels=16384 words=65536");
#endif
    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteFramebuffers(1,&fb);
    glDeleteRenderbuffers(1,&color);
    glDeleteTextures(1,&texture);
    return glGetError()==GL_NO_ERROR;
}
}
