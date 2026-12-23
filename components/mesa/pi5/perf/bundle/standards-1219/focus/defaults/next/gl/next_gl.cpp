// SPDX-License-Identifier: MIT
// Separate desktop and ES clients, each built for one renderer.
#if defined(DEVICE) == defined(REFERENCE) || defined(COMMAND_EGL_TRACE_ONLY)
#error Select exactly one of DEVICE and REFERENCE
#endif
#if !defined(TEST_ES) || (TEST_ES != 0 && TEST_ES != 1)
#error Set TEST_ES to 0 or 1
#endif
#if defined(REF45) && (defined(DEVICE) || TEST_ES)
#error REF45 is restricted to desktop software comparison
#endif
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csignal>
#include <unistd.h>
#ifdef DEVICE
#include "device.hpp"
static_assert(VOTE_STAMPS == 121);
extern bool stage_checkpoint(unsigned, unsigned);
#endif

namespace {
constexpr int W=37, H=23, TW=13, TH=9;
constexpr unsigned rows=121;
using Pixel=std::array<GLuint,4>;
using Frame=std::array<Pixel,W*H>;
static_assert(sizeof(Frame)==W*H*16);
constexpr Pixel clear={17,33,65,0};
#if TEST_ES
constexpr int majorGL=3, minorGL=2;
constexpr char lang[]="#version 320 es\nprecision highp int;\nprecision highp float;\n";
constexpr char profile[]="es32";
#elif defined(REF45)
constexpr int majorGL=4, minorGL=5;
constexpr char lang[]="#version 450 core\n";
constexpr char profile[]="gl45-control";
#else
constexpr int majorGL=4, minorGL=6;
constexpr char lang[]="#version 460 core\n";
constexpr char profile[]="gl46";
#endif

[[noreturn]] void fail(const char *what,int line) {
    std::fprintf(stderr,"GL_REFUSED line=%d reason=%s egl=%#x\n",line,what,eglGetError());
    std::exit(2);
}
#define REQUIRE(x) do { if (!(x)) fail(#x,__LINE__); } while (false)
void check(unsigned s,unsigned phase) {
#ifdef DEVICE
    REQUIRE(stage_checkpoint(s,phase));
#else
    (void)s;
    (void)phase;
#endif
    REQUIRE(glGetError()==GL_NO_ERROR);
}
GLuint shader(GLenum stage,const char *body) {
    const char *parts[]={lang,body};
    GLuint obj=glCreateShader(stage);
    REQUIRE(obj);
    glShaderSource(obj,2,parts,nullptr);
    glCompileShader(obj);
    GLint ok=0;
    glGetShaderiv(obj,GL_COMPILE_STATUS,&ok);
    if (!ok) {
        char log[1024]={};
        glGetShaderInfoLog(obj,sizeof log,nullptr,log);
        fail(log,__LINE__);
    }
    return obj;
}
GLuint program() {
    const GLuint vs=shader(GL_VERTEX_SHADER,R"(
flat out uint tag;
void main() {
    const vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));
    gl_Position=vec4(p[gl_VertexID%3],0.,1.);
    tag=uint(gl_VertexID/3);
})");
    const GLuint fs=shader(GL_FRAGMENT_SHADER,R"(
flat in uint tag;
uniform highp usampler2D tiles;
uniform uint seed;
layout(location=0) out uvec4 value;
void main() {
    uvec2 q=uvec2(gl_FragCoord.xy);
    if ((q.x+3u*q.y+tag)%7u==0u) discard;
    ivec2 at=ivec2((q.x+seed)%13u,(q.y+tag)%9u);
    uvec4 t=texelFetch(tiles,at,0);
    uint k=(t.r|(t.g<<8u)|(t.b<<16u)|(t.a<<24u))^seed;
    value=uvec4(bitfieldExtract(k,5,8),uint(bitCount(k))+q.x,
                (t.b*tag+q.y+t.a)&255u,128u+tag);
})");
    GLuint p=glCreateProgram();
    glAttachShader(p,vs);
    glAttachShader(p,fs);
    glLinkProgram(p);
    GLint ok=0;
    glGetProgramiv(p,GL_LINK_STATUS,&ok);
    if (!ok) {
        char log[1024]={};
        glGetProgramInfoLog(p,sizeof log,nullptr,log);
        fail(log,__LINE__);
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}
Pixel tile(unsigned x,unsigned y) {
    return {x*17u+y, y*23u+2u*x, (x*11u+y*19u)&255u, 255u-7u*x-5u*y};
}
Pixel expected(unsigned x,unsigned y,unsigned s) {
    const unsigned padX=s%5, padY=s%4;
    if (x<padX || x>=W-padX || y<padY || y>=H-padY || (x+3*y+s)%7==0)
        return clear;
    const unsigned seed=37*s+11;
    auto t=tile((x+seed)%TW,(y+s)%TH);
    std::uint32_t word=0;
    for (int i=3;i>=0;--i) word=word*256+t[i];
    word^=seed;
    unsigned count=0;
    for (auto v=word;v;v&=v-1) ++count;
    return {(word/32)%256,count+x,(t[2]*s+y+t[3])%256,128+s};
}
}

int main(int argc,char **argv) {
    REQUIRE(std::setvbuf(stdout,nullptr,_IOLBF,0)==0);
    REQUIRE(std::signal(SIGALRM,SIG_DFL)!=SIG_ERR);
    sigset_t set;
    REQUIRE(!sigemptyset(&set) && !sigaddset(&set,SIGALRM) && !sigprocmask(SIG_UNBLOCK,&set,nullptr));
    alarm(20);
    for (const char *key:{"MESA_GL_VERSION_OVERRIDE","MESA_GLES_VERSION_OVERRIDE","MESA_GLSL_VERSION_OVERRIDE",
        "MESA_EXTENSION_OVERRIDE","MESA_NO_ERROR","MESA_SHADER_READ_PATH","MESA_SHADER_CAPTURE_PATH",
        "MESA_SHADER_DUMP_PATH","MESA_GLSL","MESA_GLTHREAD","LIBGL_ALWAYS_INDIRECT","LD_PRELOAD","LD_AUDIT"})
        REQUIRE(!std::getenv(key));
#ifdef DEVICE
    (void)argv;
    REQUIRE(argc==1 && getuid()==geteuid() && getuid()!=0);
    constexpr char mode[]="device";
    EGLDisplay d=headless_v3d::initialize();
#else
    constexpr char mode[]="reference";
    REQUIRE(argc==1 || (argc==2 && (!std::strcmp(argv[1],"--flip") || !std::strcmp(argv[1],"--stale")
                                    || !std::strcmp(argv[1],"--clear"))));
    REQUIRE(std::getenv("LIBGL_ALWAYS_SOFTWARE") && !std::strcmp(std::getenv("LIBGL_ALWAYS_SOFTWARE"),"1"));
    REQUIRE(std::getenv("GALLIUM_DRIVER") && !std::strcmp(std::getenv("GALLIUM_DRIVER"),"llvmpipe"));
    EGLDisplay d=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
    REQUIRE(d!=EGL_NO_DISPLAY && eglInitialize(d,nullptr,nullptr));
#endif
    REQUIRE(eglBindAPI(TEST_ES ? EGL_OPENGL_ES_API : EGL_OPENGL_API));
    const EGLint attrs[]={EGL_CONTEXT_MAJOR_VERSION,majorGL,EGL_CONTEXT_MINOR_VERSION,minorGL,
#if !TEST_ES
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
#endif
        EGL_NONE};
    const EGLContext ctx=eglCreateContext(d,EGL_NO_CONFIG_KHR,EGL_NO_CONTEXT,attrs);
    REQUIRE(ctx!=EGL_NO_CONTEXT && eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,ctx));
    auto text=[](GLenum k){auto v=glGetString(k); REQUIRE(v); return reinterpret_cast<const char*>(v);};
    const char *renderer=text(GL_RENDERER), *version=text(GL_VERSION), *glsl=text(GL_SHADING_LANGUAGE_VERSION);
    GLint maj=0,min=0;
    glGetIntegerv(GL_MAJOR_VERSION,&maj);
    glGetIntegerv(GL_MINOR_VERSION,&min);
    REQUIRE(maj==majorGL && min>=minorGL);
#if !TEST_ES
    GLint mask=0;
    glGetIntegerv(GL_CONTEXT_PROFILE_MASK,&mask);
    REQUIRE(mask==GL_CONTEXT_CORE_PROFILE_BIT);
#endif
#ifdef DEVICE
    REQUIRE(!std::strcmp(renderer,"V3D 7.1.10.2"));
    REQUIRE(!std::strcmp(version,TEST_ES ? "OpenGL ES 3.2 Mesa 27.0.0-devel (git-5040b58efe)" :
        "4.6 (Core Profile) Mesa 27.0.0-devel (git-5040b58efe)"));
    REQUIRE(!std::strcmp(glsl,TEST_ES ? "OpenGL ES GLSL ES 3.20" : "4.60"));
#else
    REQUIRE(std::strncmp(renderer,"llvmpipe",8)==0);
#endif
    REQUIRE(std::printf("CONTEXT %s %s renderer=%s version=%s glsl=%s\n",mode,profile,renderer,version,glsl)>0);
    GLuint fb=0,rb=0,vao=0,tex=0;
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    glGenFramebuffers(1,&fb);
    glBindFramebuffer(GL_FRAMEBUFFER,fb);
    glGenRenderbuffers(1,&rb);
    glBindRenderbuffer(GL_RENDERBUFFER,rb);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8UI,W,H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb);
    REQUIRE(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glViewport(0,0,W,H);
    glDisable(GL_DITHER);
    glGenTextures(1,&tex);
    glBindTexture(GL_TEXTURE_2D,tex);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    std::array<GLubyte,TW*TH*4> data{};
    unsigned pos=0;
    for (int y=0;y<TH;++y) for (int x=0;x<TW;++x)
        for (auto v:tile(x,y)) data[pos++]=static_cast<GLubyte>(v);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8UI,TW,TH,0,GL_RGBA_INTEGER,GL_UNSIGNED_BYTE,data.data());
    const GLuint p=program();
    glUseProgram(p);
    GLint seed=glGetUniformLocation(p,"seed"),tiles=glGetUniformLocation(p,"tiles");
    REQUIRE(seed>=0 && tiles>=0);
    glUniform1i(tiles,0);
    std::uint32_t digest=2166136261u;
    Frame pixels{};
    for (unsigned s=1;s<=rows;++s) {
        check(s,0);
#ifdef DEVICE
        if (s==1) { REQUIRE(std::puts("READY")>=0); REQUIRE(!sleep(2)); }
#endif
        glDisable(GL_SCISSOR_TEST);
        glClearBufferuiv(GL_COLOR,0,clear.data());
        glEnable(GL_SCISSOR_TEST);
        const int dx=s%5,dy=s%4;
        glScissor(dx,dy,W-2*dx,H-2*dy);
        glUniform1ui(seed,37*s+11);
        glDrawArrays(GL_TRIANGLES,3*s,3);
        glFinish();
        check(s,1);
        pixels.fill({~0u,~0u,~0u,~0u});
        glReadPixels(0,0,W,H,GL_RGBA_INTEGER,GL_UNSIGNED_INT,pixels.data());
        check(s,2);
#ifdef REFERENCE
        if (argc==2 && s==2) {
            if (!std::strcmp(argv[1],"--flip")) pixels.back()[2]^=1;
            if (!std::strcmp(argv[1],"--stale")) pixels[4*W+4]=expected(4,4,1);
            if (!std::strcmp(argv[1],"--clear")) pixels.fill(clear);
        }
#endif
        for (unsigned i=0;i<pixels.size();++i) {
            const Pixel want=expected(i%W,i/W,s);
            for (unsigned c=0;c<4;++c) {
                if (pixels[i][c]!=want[c]) {
                    std::fprintf(stderr,"MISMATCH draw=%u xy=%u,%u channel=%u got=%u want=%u\n",
                                 s,i%W,i/W,c,pixels[i][c],want[c]);
                    return 3;
                }
                digest=(digest^pixels[i][c])*16777619u;
            }
        }
        REQUIRE(std::printf("DRAW %u hash=%08x\n",s,digest)>0);
    }
    glUseProgram(0);
    glDeleteProgram(p);
    glDeleteTextures(1,&tex);
    glDeleteVertexArrays(1,&vao);
    glDeleteFramebuffers(1,&fb);
    glDeleteRenderbuffers(1,&rb);
    glFinish();
    check(rows,3);
#ifdef DEVICE
    REQUIRE(!sleep(2));
#endif
    REQUIRE(eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    REQUIRE(eglDestroyContext(d,ctx) && eglTerminate(d) && eglReleaseThread());
    REQUIRE(std::printf("PIXEL_PASS %s %s draws=%u pixels=%u hash=%08x\n",mode,profile,rows,W*H*rows,digest)>0);
    REQUIRE(!std::fflush(stdout));
    return 0;
}
