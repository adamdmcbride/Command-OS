// SPDX-License-Identifier: MIT
// Device, software and no-device compiler checks are separate executables.
#include <csignal>
#include <cerrno>
#include <unistd.h>
#if defined(DEVICE)
#if !defined(TEST_ES) || (TEST_ES!=0 && TEST_ES!=1) || defined(COMMAND_EGL_TRACE_ONLY) || defined(REFERENCE) || defined(SHORT_CONTROL)
#error Invalid device mode
#endif
#include "device.hpp"
static_assert(VOTE_STAMPS==121);
extern bool stage_checkpoint(unsigned,unsigned);
#endif
#define GL_GLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr,"FAIL line=%d GL=%x EGL=%x\n",line,glGetError(),eglGetError());
        std::exit(1);
    }
}
#define TEST(x) check((x),__LINE__)

static void attach(GLuint program, GLenum type, const std::string &src) {
    GLuint s=glCreateShader(type);
    const char *p=src.c_str();
    glShaderSource(s,1,&p,nullptr);
    glCompileShader(s);
    GLint ok=0;
    glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if (!ok) {
        char log[1024]{};
        glGetShaderInfoLog(s,sizeof log,nullptr,log);
        std::fprintf(stderr,"%s\n%s\n",src.c_str(),log);
    }
    TEST(ok);
    glAttachShader(program,s);
    glDeleteShader(s);
}

static unsigned digest=0x811c9dc5, row=0;
static void mix(unsigned v) { digest=(digest^v)*0x1000193u; }
static void checkpoint(unsigned phase) {
#ifdef DEVICE
    TEST(stage_checkpoint(row,phase));
#else
    (void)phase;
#endif
    TEST(glGetError()==GL_NO_ERROR);
}

static void draw(const std::string &ver,const char *shape,int points,bool gs,bool readback,int seed) {
    const GLuint p=glCreateProgram();
    attach(p,GL_VERTEX_SHADER,ver+R"(
        uniform highp int tag;
        flat out highp int vs;
        void main(){vs=tag;gl_Position=vec4(0,0,0,1);}
    )");
    attach(p,GL_TESS_CONTROL_SHADER,ver+R"(
        layout(vertices=1) out;
        flat in highp int vs[];
        flat out highp int tc[];
        void main(){
            tc[gl_InvocationID]=vs[0]+3;
            gl_out[gl_InvocationID].gl_Position=gl_in[0].gl_Position;
            gl_TessLevelOuter[0]=1.;gl_TessLevelOuter[1]=1.;
            gl_TessLevelOuter[2]=1.;gl_TessLevelOuter[3]=1.;
            gl_TessLevelInner[0]=1.;gl_TessLevelInner[1]=1.;
        }
    )");
    attach(p,GL_TESS_EVALUATION_SHADER,ver+"layout("+shape+R"(,equal_spacing,point_mode) in;
        flat in highp int tc[];
        flat out highp int te;
        void main(){te=tc[0]*2;gl_Position=gl_in[0].gl_Position;}
    )");
    if(gs) attach(p,GL_GEOMETRY_SHADER,ver+R"(
        layout(points) in;
        layout(triangle_strip,max_vertices=4) out;
        flat in highp int te[];
        flat out highp int geo;
        void main(){
            for(int i=0;i<4;++i){
                gl_Position=vec4((i<2)?-1.:1.,(i%2==0)?1.:-1.,0.,1.);
                geo=te[0]+1;EmitVertex();
            }
            EndPrimitive();
        }
    )");
    attach(p,GL_FRAGMENT_SHADER,ver+(gs?"flat in highp int geo;\n":"flat in highp int te;\n")+
        "layout(location=0) out highp uvec4 color;void main(){color=uvec4("+
        (gs?"geo":"te")+",33,71,255);}\n");
    const char *name=gs?"geo":"te";
    glTransformFeedbackVaryings(p,1,&name,GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(p);
    GLint ok=0;
    glGetProgramiv(p,GL_LINK_STATUS,&ok);
    if(!ok) {char log[2048]{};glGetProgramInfoLog(p,sizeof log,nullptr,log);std::fprintf(stderr,"%s\n",log);}
    TEST(ok);
    glUseProgram(p);
    GLint loc=glGetUniformLocation(p,"tag");
    TEST(loc>=0);
    glUniform1i(loc,seed);
    // Transform feedback expands the strip into two independent triangles.
    const int count=gs?points*2:points;
    const int words=gs?3*count:count;
    const int value=2*(seed+3)+int(gs);
    constexpr int guard=16,capacity=24;
    std::array<GLint,2*guard+capacity> init{};
    init.fill(-7);
    TEST(words<=capacity);
    GLuint target,query;
    glGenBuffers(1,&target);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,target);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER,sizeof init,init.data(),GL_DYNAMIC_READ);
    int range=words;
#ifdef SHORT_CONTROL
    if(gs && points==2) range=8;
#endif
    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,0,target,guard*4,range*4);
    glGenQueries(1,&query);
    const GLuint clear[]={3,5,7,11};
    ++row;
    checkpoint(0);
#ifdef DEVICE
    if(row==1) {TEST(std::puts("READY")>=0);TEST(!sleep(2));}
#endif
    glClearBufferuiv(GL_COLOR,0,clear);
    if(!gs) glEnable(GL_RASTERIZER_DISCARD);
    glPatchParameteri(GL_PATCH_VERTICES,1);
    TEST(glGetError()==GL_NO_ERROR);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN,query);
    glBeginTransformFeedback(gs?GL_TRIANGLES:GL_POINTS);
    TEST(glGetError()==GL_NO_ERROR);
    glDrawArrays(GL_PATCHES,0,1);
    TEST(glGetError()==GL_NO_ERROR);
    glEndTransformFeedback();
    glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
    glDisable(GL_RASTERIZER_DISCARD);
    glFlush();
    TEST(glGetError()==GL_NO_ERROR);
    if(readback) {
        GLsync sync=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        TEST(sync);
        GLenum status=glClientWaitSync(sync,GL_SYNC_FLUSH_COMMANDS_BIT,1000000000);
        TEST(status==GL_ALREADY_SIGNALED || status==GL_CONDITION_SATISFIED);
        glDeleteSync(sync);
        checkpoint(1);
        GLuint actual=0;
        glGetQueryObjectuiv(query,GL_QUERY_RESULT,&actual);
        if(actual!=unsigned(count)) std::fprintf(stderr,"count %u expected %d\n",actual,count);
        TEST(actual==unsigned(count));
        mix(actual);
        const auto *data=static_cast<const GLint *>(glMapBufferRange(
            GL_TRANSFORM_FEEDBACK_BUFFER,0,sizeof init,GL_MAP_READ_BIT));
        TEST(data);
        for(int i=0;i<int(init.size());++i)
            TEST(data[i]==(i>=guard && i<guard+words?value:-7));
        for(int j=0;j<words;++j) mix(data[guard+j]);
        TEST(glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER));
        std::array<GLuint,32*32*4> pixels{};
        glReadPixels(0,0,32,32,GL_RGBA_INTEGER,GL_UNSIGNED_INT,pixels.data());
        checkpoint(2);
        const GLuint expect[]={GLuint(value),33,71,255};
        for(unsigned i=0;i<pixels.size();++i) TEST(pixels[i]==(gs?expect:clear)[i%4]);
        for(auto x:pixels) mix(x);
    }
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,0);
    glDeleteBuffers(1,&target);glDeleteQueries(1,&query);
    glUseProgram(0);glDeleteProgram(p);
    TEST(glGetError()==GL_NO_ERROR);
    if(readback) TEST(std::printf("DRAW %u hash=%08x\n",row,digest)>0);
    else TEST(std::printf("SUBMITTED %u %s gs=%d seed=%d words=%d\n",row,shape,int(gs),seed,words)>0);
}

int main(int argc,char **argv) {
    std::setvbuf(stdout,nullptr,_IONBF,0);
    TEST(std::signal(SIGALRM,SIG_DFL)!=SIG_ERR);
    sigset_t set;
    TEST(!sigemptyset(&set) && !sigaddset(&set,SIGALRM) && !sigprocmask(SIG_UNBLOCK,&set,nullptr));
    alarm(20);
    for(const char *key:{"MESA_GL_VERSION_OVERRIDE","MESA_GLES_VERSION_OVERRIDE","MESA_GLSL_VERSION_OVERRIDE",
        "MESA_EXTENSION_OVERRIDE","MESA_NO_ERROR","MESA_SHADER_READ_PATH","MESA_SHADER_CAPTURE_PATH",
        "MESA_SHADER_DUMP_PATH","MESA_GLSL","MESA_GLTHREAD","LIBGL_ALWAYS_INDIRECT","LD_AUDIT"})
        TEST(!std::getenv(key));
#ifdef DEVICE
    (void)argv;
    TEST(argc==1 && getuid()==geteuid() && getuid()!=0);
    constexpr bool es=TEST_ES,ref=false,readback=true;
    constexpr auto mode="device";
    auto display=headless_v3d::initialize();
#else
    TEST(argc==3 && access("/dev/dri",F_OK)!=0 && errno==ENOENT);
    const bool ref=!std::strcmp(argv[1],"ref");
    TEST(ref || !std::strcmp(argv[1],"compile"));
    const bool readback=ref;
    const auto mode=ref?"reference":"compile";
    auto shim=std::getenv("LD_PRELOAD");
    TEST(ref?!shim:shim && std::strstr(shim,"libv3d_noop_drm_shim.so"));
    const bool es=!std::strcmp(argv[2],"es");
    TEST(es || !std::strcmp(argv[2],"gl"));
    auto display=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
    TEST(display && eglInitialize(display,nullptr,nullptr));
#endif
    TEST(eglBindAPI(es?EGL_OPENGL_ES_API:EGL_OPENGL_API));
    EGLint cfg[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,
        es?EGL_OPENGL_ES3_BIT:EGL_OPENGL_BIT,EGL_NONE};
    EGLConfig config;EGLint n=0;
    TEST(eglChooseConfig(display,cfg,&config,1,&n) && n==1);
    EGLint ctx[]={EGL_CONTEXT_MAJOR_VERSION,es?3:4,EGL_CONTEXT_MINOR_VERSION,es?2:ref?5:6,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    if(es) ctx[4]=EGL_NONE;
    auto c=eglCreateContext(display,config,nullptr,ctx);
    TEST(c && eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,c));
    auto r=reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    TEST(r && (ref?std::strstr(r,"llvmpipe")!=nullptr:std::strcmp(r,"V3D 7.1.10.2")==0));
    auto version=reinterpret_cast<const char*>(glGetString(GL_VERSION));
    auto lang=reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION));
    auto profile=es?"es32":ref?"gl45-control":"gl46";
    TEST(version && lang);
    if(!ref) {
        TEST(!std::strcmp(version,es?"OpenGL ES 3.2 Mesa 27.0.0-devel (git-5040b58efe)":
            "4.6 (Core Profile) Mesa 27.0.0-devel (git-5040b58efe)"));
        TEST(!std::strcmp(lang,es?"OpenGL ES GLSL ES 3.20":"4.60"));
    }
    TEST(std::printf("CONTEXT %s %s renderer=%s version=%s glsl=%s\n",mode,profile,r,version,lang)>0);
    GLuint fbo,rb,vao;
    glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glGenRenderbuffers(1,&rb);glBindRenderbuffer(GL_RENDERBUFFER,rb);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA32UI,32,32);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb);
    TEST(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glGenVertexArrays(1,&vao);glBindVertexArray(vao);
    glViewport(0,0,32,32);
    std::string ver=es?"#version 320 es\nprecision highp float;precision highp int;\n":
        ref?"#version 450 core\n":"#version 460 core\n";
    const char *shapes[]={"isolines","triangles","quads"};
    for(int i=0;i<121;++i)
        draw(ver,shapes[i%3],2+i%3,i%6>=3,readback,5+(i+1)*7);
    glDeleteVertexArrays(1,&vao);glDeleteRenderbuffers(1,&rb);glDeleteFramebuffers(1,&fbo);
    TEST(row==121);
    if(readback){glFinish();checkpoint(3);}
#ifdef DEVICE
    TEST(!sleep(2));
#endif
    TEST(eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    TEST(eglDestroyContext(display,c) && eglTerminate(display));
    if(readback) TEST(std::printf("POINT_PASS %s %s draws=121 pixels=123904 hash=%08x\n",mode,profile,digest)>0);
    else std::puts("COMPILE_ONLY_PASS");
    TEST(std::fflush(stdout)==0);
}
