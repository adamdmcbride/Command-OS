// SPDX-License-Identifier: MIT
#define GL_GLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

[[noreturn]] static void fail(const char *why) {
    fprintf(stderr, "FAIL %s GL=%x EGL=%x\n",why,glGetError(),eglGetError());
    exit(2);
}
static GLuint program(int n) {
    std::string ctrl="#version 450 core\nlayout(vertices=3) out; uniform int seed;\n";
    std::string eval="#version 450 core\nlayout(triangles,equal_spacing,ccw) in; flat out uvec4 result;\n";
    std::string stores,loads;
    for (int k=0;k<n;k++) {
        std::string name="v"+std::to_string(k);
        ctrl+="out vec4 "+name+"[];\n";
        eval+="in vec4 "+name+"[];\n";
        stores+=name+"[gl_InvocationID]=vec4(1,2,3,4)+float(seed+"+
            std::to_string(4*k)+"+gl_InvocationID);\n";
        loads+="result+=uvec4("+name+"["+std::to_string(k%3)+"])*"+std::to_string(k+1)+"u;\n";
    }
    ctrl+="void main(){"+stores+"if(gl_InvocationID==0){gl_TessLevelInner[0]=1;gl_TessLevelOuter[0]=1;gl_TessLevelOuter[1]=1;gl_TessLevelOuter[2]=1;}}";
    eval+="void main(){gl_Position=vec4(4*gl_TessCoord.xy-1,0,1);result=uvec4(0);"+loads+"}";
    const char* texts[]={"#version 450 core\nvoid main(){gl_Position=vec4(0,0,0,1);}",ctrl.c_str(),eval.c_str(),
        "#version 450 core\nflat in uvec4 result; layout(location=0) out uvec4 pixel; void main(){pixel=result;}"};
    GLenum types[]={GL_VERTEX_SHADER,GL_TESS_CONTROL_SHADER,GL_TESS_EVALUATION_SHADER,GL_FRAGMENT_SHADER};
    GLuint p=glCreateProgram();
    char msg[2048]={};
    GLint ok;
    for(int i=0;i<4;i++){
        GLuint s=glCreateShader(types[i]);glShaderSource(s,1,&texts[i],nullptr);glCompileShader(s);
        glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
        if(!ok){glGetShaderInfoLog(s,sizeof msg,nullptr,msg);fail(msg);}
        glAttachShader(p,s);glDeleteShader(s);
    }
    glLinkProgram(p);glGetProgramiv(p,GL_LINK_STATUS,&ok);
    if(!ok){glGetProgramInfoLog(p,sizeof msg,nullptr,msg);fprintf(stderr,"LINK n=%d %s\n",n,msg);glDeleteProgram(p);return 0;}
    return p;
}
int main(int argc,char**argv){
    if(argc!=2)return 1;
    bool old=!strcmp(argv[1],"old"), ref=!strcmp(argv[1],"pixels");
    if(!old&&!ref&&strcmp(argv[1],"new"))return 1;
    setbuf(stdout,nullptr);
    EGLDisplay d=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
    if(!eglInitialize(d,nullptr,nullptr)||!eglBindAPI(EGL_OPENGL_API))fail("EGL");
    EGLint attr[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,5,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    EGLContext ctx=eglCreateContext(d,EGL_NO_CONFIG_KHR,EGL_NO_CONTEXT,attr);
    if(!ctx||!eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,ctx))fail("context");
    const char *renderer=(const char*)glGetString(GL_RENDERER);
    if(!renderer||!strstr(renderer,ref?"llvmpipe":"V3D 7.1"))fail("identity");
    printf("WIDTH %s %s\n",renderer,glGetString(GL_VERSION));
    int errors=0;
    for(auto e:{GL_MAX_TESS_CONTROL_INPUT_COMPONENTS,GL_MAX_TESS_CONTROL_OUTPUT_COMPONENTS,
                GL_MAX_TESS_EVALUATION_INPUT_COMPONENTS,GL_MAX_TESS_EVALUATION_OUTPUT_COMPONENTS}) {
        int x=0;glGetIntegerv(e,&x);printf("LIMIT %x %d\n",e,x);
        errors+=ref?x<128:x!=(old?64:128);
    }
    GLuint vao,fb,rb;glGenVertexArrays(1,&vao);glBindVertexArray(vao);
    glGenFramebuffers(1,&fb);glBindFramebuffer(GL_FRAMEBUFFER,fb);
    glGenRenderbuffers(1,&rb);glBindRenderbuffer(GL_RENDERBUFFER,rb);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA32UI,8,8);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)fail("FBO");
    glViewport(0,0,8,8);glPatchParameteri(GL_PATCH_VERTICES,3);
    int draws=0,pixels=0;
    for(int n:{1,16,17,24,31,32,16}){
        GLuint p=program(n);
        bool want=!old||n<=16;
        printf("LINK %d %u\n",n,p!=0);
        errors+=(p!=0)!=want;
        if(!p)continue;
        glUseProgram(p);
        GLint loc=glGetUniformLocation(p,"seed");if(loc<0)fail("seed");
        for(int seed:{3,29}){
            GLuint clear[4]={};glClearBufferuiv(GL_COLOR,0,clear);glUniform1i(loc,seed);
            glDrawArrays(GL_PATCHES,0,3);glFinish();
            if(glGetError())fail("draw");
            ++draws;
            if(ref){
                GLuint v[64][4];glReadPixels(0,0,8,8,GL_RGBA_INTEGER,GL_UNSIGNED_INT,v);
                if(glGetError())fail("read");
                for(int c=0;c<4;c++){
                    GLuint expected=0;
                    for(int k=0;k<n;k++)expected+=(k+1)*(c+1+seed+4*k+k%3);
                    for(auto &pixel:v)if(pixel[c]!=expected)fail("pixel");
                }
                pixels+=64;
            }
        }
        glUseProgram(0);glDeleteProgram(p);
    }
    glDeleteRenderbuffers(1,&rb);glDeleteFramebuffers(1,&fb);glDeleteVertexArrays(1,&vao);
    if(glGetError()||!eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT)||
       !eglDestroyContext(d,ctx)||!eglTerminate(d))fail("teardown");
    printf("RESULT draws=%d pixels=%d errors=%d\n",draws,pixels,errors);
    return errors?3:0;
}
