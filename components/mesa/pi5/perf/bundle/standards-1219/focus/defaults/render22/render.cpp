// SPDX-License-Identifier: MIT
// Offscreen diagnostic only. No window, presentation or benchmark score.
#if defined(DEVICE) == defined(REFERENCE) || defined(COMMAND_EGL_TRACE_ONLY)
#error Build one of DEVICE and REFERENCE
#endif
#define EGL_EGLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "shaders.inc"
#ifdef DEVICE
#include "device.hpp"
#include "linux_probe.hpp"
static_assert(reset78::draws==121);
extern bool stage_checkpoint(unsigned,unsigned);
#endif

namespace {
using U=unsigned long long;
constexpr int W=1920,H=1080;
enum Mode {full,nodiv,unit,nonorm,both,flat,modes};
constexpr const char* label[]={"full","nodiv","unit","nonorm","both","flat"};
[[noreturn]] void fail(const char* s,int line) {
    std::fprintf(stderr,"RENDER_REFUSED %d %s\n",line,s);
    std::exit(2);
}
#define CHECK(x) do { if(!(x)) fail(#x,__LINE__); } while(0)
void point(unsigned i,unsigned phase) {
    CHECK(glGetError()==GL_NO_ERROR);
#ifdef DEVICE
    CHECK(stage_checkpoint(i,phase));
#else
    (void)i;(void)phase;
#endif
}
#ifdef DEVICE
reset78::Client client;
U render_time() {
    CHECK(reset78::id(client.fd)==client.number);
    std::ifstream in("/proc/thread-self/fdinfo/"+std::to_string(client.fd));
    U v=0;
    unsigned count=0;
    for(std::string s;std::getline(in,s);) {
        const std::string key="drm-engine-render:";
        if(s.compare(0,key.size(),key)!=0)continue;
        const char* p=s.data()+key.size();
        while(*p==' '||*p=='\t')++p;
        auto r=std::from_chars(p,s.data()+s.size(),v);
        CHECK(r.ec==std::errc{}&&std::string_view(r.ptr)==" ns");
        ++count;
    }
    CHECK(count==1&&in.eof()&&!in.bad());
    return v;
}
#else
U render_time(){return 0;}
#endif
void change(std::string &s,const std::string &from,const std::string &to) {
    auto p=s.find(from);
    CHECK(p!=s.npos&&s.find(from,p+1)==s.npos);
    s.replace(p,from.size(),to);
}
GLuint program(unsigned mode) {
    std::string vs="precision highp float;\n";
    std::string fs=vs+"const vec4 MaterialDiffuse=vec4(0.,0.,1.,1.);\n"+fragment;
    vs+=vertex;
    change(fs,"$DO_LIGHTS$","gl_FragColor=vec4(0.);\n gl_FragColor+=compute_color(vec4(0.,1.,0.,1.),vec4(.8,.8,.8,1.));");
    if(mode==nodiv||mode==both)change(fs,"/vertex_position.w","");
    if(mode==unit)change(fs,"normalize(vertex_normal)","vertex_normal");
    if(mode==nonorm||mode==both) {
        for(int k=0;k<3;++k) {
            auto pos=fs.find("normalize(");
            CHECK(pos!=fs.npos);
            fs.erase(pos,9);
        }
        CHECK(fs.find("normalize(")==fs.npos);
    }
    if(mode==flat)fs="precision highp float; void main(){ gl_FragColor=vec4(1.); }";
    GLuint p=glCreateProgram();
    CHECK(p);
    auto attach=[p](GLenum type,const std::string& text) {
        GLuint sh=glCreateShader(type);
        CHECK(sh);
        const char* src=text.c_str();
        glShaderSource(sh,1,&src,nullptr);
        glCompileShader(sh);
        GLint ok=0;
        glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);
        CHECK(ok);
        glAttachShader(p,sh);
        glDeleteShader(sh);
    };
    attach(GL_VERTEX_SHADER,vs);
    attach(GL_FRAGMENT_SHADER,fs);
    glBindAttribLocation(p,0,"position");
    glBindAttribLocation(p,1,"normal");
    glLinkProgram(p);
    GLint ok=0;
    glGetProgramiv(p,GL_LINK_STATUS,&ok);
    CHECK(ok);
    glUseProgram(p);
    GLfloat matrix[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    for(auto name:{"ModelViewProjectionMatrix","NormalMatrix","ModelViewMatrix"}){
        const GLint u=glGetUniformLocation(p,name);
        if(u<0) { CHECK(mode==flat&&std::strcmp(name,"ModelViewProjectionMatrix"));continue; }
        if(!std::strcmp(name,"ModelViewMatrix"))matrix[14]=-.75f;
        glUniformMatrix4fv(u,1,GL_FALSE,matrix);
    }
    return p;
}
void validate(unsigned mode,const unsigned char* image) {
    // Constant +Z normals. Model view is affine, so w is exactly 1.
    for(int j=0;j<9;++j)for(int i=0;i<16;++i) {
        int px=60+120*i,py=60+120*j;
        double x=(2*px+1.)/W-1,y=(2*py+1.)/H-1,z=.75;
        bool raw=mode==both||mode==nonorm;
        double eye=raw?1.:std::sqrt(x*x+y*y+z*z);
        double light=raw?1.:std::sqrt(x*x+(1-y)*(1-y)+z*z);
        double r=(z*z-x*x+y*(1-y))/(eye*light);
        double grey=.02+.8*std::pow(std::max(0.,r),100.);
        for(int c=0;c<4;++c) {
            double v=(mode==flat||c==3)?1.:grey+(c==2?.8*z/light:0.);
            long ideal=std::lround(255.*std::min(1.,v));
            CHECK(std::abs(ideal-int(image[(py*W+px)*4+c]))<=1);
        }
    }
}
U digest(const std::vector<unsigned char>& pixels) {
    U hash=14695981039346656037ull;
    for(auto byte:pixels)hash=(hash^byte)*1099511628211ull;
    return hash;
}
unsigned variant(unsigned draw) {
    if(draw==1)return full;
    unsigned k=draw-2,r=k/modes,c=k%modes;
    return (r%6+(r/6%2?5-c:c))%6;
}
}
int main(int argc,char**argv) {
    std::setvbuf(stdout,nullptr,_IONBF,0);
#ifdef DEVICE
    CHECK(argc==1&&argv&&alarm(40)==0);
    auto d=headless_v3d::initialize();
    EGLConfig cfg=EGL_NO_CONFIG_KHR;
    EGLSurface surface=EGL_NO_SURFACE;
#else
    CHECK(argc==1||(argc==2&&!std::strcmp(argv[1],"corrupt")));
    const EGLint angle[]={0x3203,0x3450,0x3209,0x3487,EGL_NONE}; // Vulkan SwiftShader
    auto d=eglGetPlatformDisplayEXT(0x3202,nullptr,angle);
    CHECK(d!=EGL_NO_DISPLAY&&eglInitialize(d,nullptr,nullptr));
    EGLConfig cfg;
    EGLint n=0;
    const EGLint conf[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_NONE};
    CHECK(eglChooseConfig(d,conf,&cfg,1,&n)&&n==1);
    const EGLint dims[]={EGL_WIDTH,1,EGL_HEIGHT,1,EGL_NONE};
    auto surface=eglCreatePbufferSurface(d,cfg,dims);
    CHECK(surface!=EGL_NO_SURFACE);
#endif
    CHECK(eglBindAPI(EGL_OPENGL_ES_API));
    const EGLint attrs[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};
    auto ctx=eglCreateContext(d,cfg,EGL_NO_CONTEXT,attrs);
    CHECK(ctx!=EGL_NO_CONTEXT&&eglMakeCurrent(d,surface,surface,ctx));
    auto name=(const char*)glGetString(GL_RENDERER);
    auto version=(const char*)glGetString(GL_VERSION);
    CHECK(name&&version);
#ifdef DEVICE
    CHECK(!std::strcmp(name,"V3D 7.1.10.2")&&!std::strncmp(version,"OpenGL ES 3.",12));
    reset78::Failure why{};
    auto found=reset78::snapshot(why);
    CHECK(found&&reset78::live(*found,why));
    client=*found;
    std::printf("V3D client=%llu\n",U(client.number));
#else
    CHECK(std::strstr(name,"SwiftShader"));
#endif
    std::printf("RENDERER %s / %s\n",name,version);
    GLuint texture=0,fbo=0,buf=0;
    glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,W,H,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    for(auto attr:{GL_RED_BITS,GL_GREEN_BITS,GL_BLUE_BITS,GL_ALPHA_BITS,GL_SAMPLES}){
        GLint bits=-1;glGetIntegerv(attr,&bits);CHECK(bits==(attr==GL_SAMPLES?0:8));
    }
    glViewport(0,0,W,H);
    glDisable(GL_DITHER);
    glClearColor(1,0,1,0);
    constexpr GLfloat v[]={-1,-1,0, 0,0,1, 3,-1,0, 0,0,1, -1,3,0, 0,0,1};
    glGenBuffers(1,&buf);glBindBuffer(GL_ARRAY_BUFFER,buf);
    glBufferData(GL_ARRAY_BUFFER,sizeof(v),v,GL_STATIC_DRAW);
    for(unsigned i=0;i<2;++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i,3,GL_FLOAT,GL_FALSE,6*sizeof(GLfloat),reinterpret_cast<void*>(i*3*sizeof(GLfloat)));
    }
    std::array<GLuint,modes> p{};
    for(unsigned m=0;m<modes;++m)p[m]=program(m);
    std::vector<unsigned char> pixels(W*H*4);
    std::array<U,modes> hashes{};
    glFinish();
    CHECK(glGetError()==GL_NO_ERROR);
    std::puts("READY");
#ifdef DEVICE
    CHECK(!sleep(2));
#endif
    for(unsigned i=1;i<=121;++i) {
        unsigned m=variant(i);
        glUseProgram(p[m]);
        point(i,0);
        U before=render_time();
        auto t=std::chrono::steady_clock::now();
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES,0,3);
        glFinish();
        auto dt=std::chrono::steady_clock::now()-t;
        U after=render_time();
        point(i,1);
#ifdef DEVICE
        CHECK(after>before);
#endif
        bool read_all=i<=7||i>115;
        if(read_all) {
            glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
#ifdef REFERENCE
            if(argc==2&&i==2)pixels[(60*W+60)*4+3]=0;
#endif
            validate(m,pixels.data());
            U h=digest(pixels);
            CHECK(h&&(!hashes[m]||hashes[m]==h));
            hashes[m]=h;
        } else {
            unsigned char center[4]{};
            glReadPixels(W/2,H/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,center);
            CHECK(center[3]==255);
        }
        point(i,2);
        std::printf("DRAW %u hash=%016llx mode=%s complete=%d wall=%llu render=%llu\n",
            i,hashes[m],label[m],int(read_all),U(std::chrono::duration_cast<std::chrono::nanoseconds>(dt).count()),after-before);
    }
    CHECK(hashes[full]==hashes[nodiv]&&hashes[full]==hashes[unit]);
    CHECK(hashes[nonorm]==hashes[both]&&hashes[nonorm]!=hashes[full]);
    CHECK(hashes[flat]!=hashes[full]&&hashes[flat]!=hashes[nonorm]);
    glFinish();point(121,3);
#ifdef DEVICE
    CHECK(!sleep(2));
#endif
    glUseProgram(0);
    for(auto prog:p)glDeleteProgram(prog);
    glDeleteBuffers(1,&buf);glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&texture);
    CHECK(glGetError()==GL_NO_ERROR);
    CHECK(eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    CHECK(eglDestroyContext(d,ctx));
#ifdef REFERENCE
    CHECK(eglDestroySurface(d,surface));
#endif
    CHECK(eglTerminate(d)&&eglReleaseThread());
    std::puts("OFFSCREEN_PASS 121");
}
