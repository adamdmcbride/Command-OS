#if !defined(COMPILER_INSPECTION_ONLY) || defined(NDEBUG)
#error Use only with assertions and the no-device compiler shim.
#endif
#include <cerrno>
#include <sys/stat.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <cassert>
static void attach(GLuint p,GLenum type,const std::string &s) {
    auto sh=glCreateShader(type);
    const char *ptr=s.data();
    glShaderSource(sh,1,&ptr,nullptr);glCompileShader(sh);
    int ok=0;glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);
    if (!ok){ char buf[2048]{};glGetShaderInfoLog(sh,sizeof(buf),nullptr,buf);std::fprintf(stderr,"%s\n",buf); }
    assert(ok);glAttachShader(p,sh);glDeleteShader(sh);
}
int main(int argc,char **argv) {
    struct stat device{};
    if (lstat("/dev/dri", &device) != -1 || errno != ENOENT) return 2;
    assert(argc==3);
    auto d=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
    assert(d && eglInitialize(d,nullptr,nullptr));
    EGLConfig cfg;int n=0;
    EGLint a[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    assert(eglChooseConfig(d,a,&cfg,1,&n)&&n==1);
    EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE},sa[]={EGL_WIDTH,64,EGL_HEIGHT,64,EGL_NONE};
    auto c=eglCreateContext(d,cfg,nullptr,ca);
    auto surf=eglCreatePbufferSurface(d,cfg,sa);
    assert(c && surf && eglMakeCurrent(d,surf,surf,c));
    auto renderer=(const char*)glGetString(GL_RENDERER);
    assert(renderer && !std::strcmp(renderer,"V3D 7.1.10.2"));
    std::string prec="precision "+std::string(argv[1])+" float;\n";
    const std::string name(argv[2]);
    assert(!std::strcmp(argv[1],"mediump") || !std::strcmp(argv[1],"highp"));
    const std::string vs=prec+R"(
        attribute vec2 pos;
        varying vec2 uv;
        void main(){
            uv=pos*0.5+0.5;
            gl_Position=vec4(pos,0.0,1.0);
        })";
    std::string fs="#extension GL_OES_standard_derivatives : require\n"+prec+R"(
        uniform sampler2D src;
        uniform vec4 tint;
        uniform vec3 bias;
        uniform mat3 matrix;
        uniform vec2 extent;
        uniform float radius;
        varying vec2 uv;
        void main(){
            vec4 c=texture2D(src,uv);
    )";
    if(name=="modulate") fs+="c*=tint;\n";
    else if(name=="matrix") fs+="c.rgb=matrix*c.rgb+bias*c.a;\n";
    else if(name=="unpremul" || name=="combined" || name=="corner"){
        if(name!="corner") fs+=R"(
            if(c.a>0.0) {
                vec3 linear=c.rgb/c.a;
                c.rgb=clamp(matrix*linear+bias,0.0,1.0)*c.a;
            }
        )";
        if(name!="unpremul") fs+=R"(
            vec2 delta=abs(uv-0.5)*extent-extent*0.5+radius;
            float distance=length(max(delta,vec2(0.0)))-radius;
            c*=clamp(0.5-distance/max(fwidth(distance),0.25),0.0,1.0);
        )";
    } else assert(name=="plain");
    fs+="gl_FragColor=c;}";
    GLuint tex;
    glGenTextures(1,&tex);
    glBindTexture(GL_TEXTURE_2D,tex);
    const unsigned char rgba[]={0,51,102,255};
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    auto p=glCreateProgram();
    attach(p,GL_VERTEX_SHADER,vs);attach(p,GL_FRAGMENT_SHADER,fs);
    glLinkProgram(p);int ok;glGetProgramiv(p,GL_LINK_STATUS,&ok);assert(ok);
    glUseProgram(p);glDrawArrays(GL_TRIANGLES,0,3);
    assert(glGetError()==GL_NO_ERROR);
    std::printf("COMPILED %s %s %s\n",renderer,argv[1],argv[2]);
}
