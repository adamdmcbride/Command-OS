// SPDX-License-Identifier: MIT
#pragma once
#include "reference.hpp"
#include <GLES3/gl3.h>
#include <array>
#include <cstdio>
#include <vector>

namespace sweep {
using namespace exact;
constexpr W side=512, pixels=side*side, passes=2*u/pixels, guard=32;
constexpr W marker=0xdeadbeef;
using Pixel=std::array<W,4>;
using Buffer=std::vector<W>;
static_assert(passes==64 && pixels*passes==2*u);
inline Pixel want(W i) {
    const W m=i%u, x=127*u+i, y=127*u+((i*1664525u+1013904223u)%u);
    const W q=sqrt_sig(Wide(u+m)<<(23+i/u));
    return {126*u+q,125*u+rounded(Wide(1)<<47,q),div_ref(127*u,x),div_ref(y,x)};
}
inline bool valid(const Buffer &b,W pass,bool log) {
    if (pass>=passes || b.size()!=4*pixels+2*guard) return false;
    for (W j=0;j<guard;j++)
        if (b[j]!=marker || b[b.size()-1-j]!=marker) return false;
    for (W j=0;j<pixels;j++) {
        W i=pass*pixels+j;
        auto expected=want(i);
        for (W k=0;k<4;k++) {
            W actual=b[guard+4*j+k];
            if(actual!=expected[k]) {
                if(log)std::fprintf(stderr,"SWEEP_HOLD i=%u channel=%u got=%08x want=%08x\n",i,k,actual,expected[k]);
                return false;
            }
        }
    }
    return true;
}
inline bool selftest() {
    Buffer b(4*pixels+2*guard,marker);
    for (W i=0;i<pixels;++i) {
        const auto p=want(i);
        for (W k=0;k<4;k++) b[guard+4*i+k]=p[k];
    }
    if(!valid(b,0,false) || valid(b,1,false) || valid(b,passes,false))return false;
    for(W i:{0u,guard,guard+1,guard+2,guard+3,4*pixels+2*guard-1}) {
        b[i]^=1;
        if(valid(b,0,false))return false;
        b[i]^=1;
    }
    b.pop_back();
    return !valid(b,0,false);
}
inline bool run() {
    const char *vs=R"(#version 300 es
    void main() {
        gl_Position=vec4(gl_VertexID==1?3.0:-1.0,gl_VertexID==2?3.0:-1.0,0.,1.);
    })";
    const char *fs=R"(#version 300 es
    precision highp float;
    precision highp int;
    uniform uint start_index;
    layout(location=0) out highp uvec4 bits;
    void main() {
        uint i=start_index+uint(gl_FragCoord.y)*512u+uint(gl_FragCoord.x);
        float x=uintBitsToFloat(0x3f800000u+i);
        float y=uintBitsToFloat(0x3f800000u+((i*1664525u+1013904223u)&0x7fffffu));
        bits=floatBitsToUint(vec4(sqrt(x),inversesqrt(x),1.0/x,y/x));
    })";
    GLuint program=glCreateProgram();
    for(auto type:{GL_VERTEX_SHADER,GL_FRAGMENT_SHADER}) {
        GLuint shader=glCreateShader(type);
        glShaderSource(shader,1,type==GL_VERTEX_SHADER?&vs:&fs,nullptr);
        glCompileShader(shader);
        GLint ok=0;
        glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if(!ok)return false;
        glAttachShader(program,shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    GLint ok=0;
    glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(!ok)return false;
    glUseProgram(program);
    auto loc=glGetUniformLocation(program,"start_index");
    if(loc<0)return false;
    GLuint color=0,fb=0;
    glGenRenderbuffers(1,&color);
    glBindRenderbuffer(GL_RENDERBUFFER,color);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA32UI,side,side);
    glGenFramebuffers(1,&fb);
    glBindFramebuffer(GL_FRAMEBUFFER,fb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,color);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)return false;
    glDisable(GL_SCISSOR_TEST);
    glDisableVertexAttribArray(0);
    glViewport(0,0,side,side);
    Buffer b(4*pixels+2*guard,marker);
    for(W pass=0;pass<passes;++pass) {
        glUniform1ui(loc,pass*pixels);
        glDrawArrays(GL_TRIANGLES,0,3);
        if(glGetError()!=GL_NO_ERROR)return false;
#ifdef COMPILER_INSPECTION_ONLY
        break;
#else
        GLsync fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        if(!fence)return false;
        auto status=glClientWaitSync(fence,GL_SYNC_FLUSH_COMMANDS_BIT,1000000000ull);
        glDeleteSync(fence);
        if(status!=GL_ALREADY_SIGNALED && status!=GL_CONDITION_SATISFIED)return false;
        glReadPixels(0,0,side,side,GL_RGBA_INTEGER,GL_UNSIGNED_INT,b.data()+guard);
        if(glGetError()!=GL_NO_ERROR || !valid(b,pass,true))return false;
#endif
    }
    glUseProgram(0);
    glDeleteProgram(program);
    glDeleteFramebuffers(1,&fb);
    glDeleteRenderbuffers(1,&color);
    if(glGetError()!=GL_NO_ERROR)return false;
#ifndef COMPILER_INSPECTION_ONLY
    std::puts("SWEEP_PASS draws=64 pixels=16777216 words=67108864");
#endif
    return true;
}
}
