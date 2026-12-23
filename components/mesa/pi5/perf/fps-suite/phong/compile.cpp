#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <cassert>
static std::string file(const char* path) {
    std::ifstream in(path);
    assert(in);
    return {std::istreambuf_iterator<char>(in),{}};
}
static void attach(GLuint p,GLenum type,const std::string &s) {
    auto sh=glCreateShader(type);
    const char *ptr=s.data();
    glShaderSource(sh,1,&ptr,nullptr);glCompileShader(sh);
    int ok=0;glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);
    if (!ok){ char buf[2048]{};glGetShaderInfoLog(sh,sizeof(buf),nullptr,buf);std::fprintf(stderr,"%s\n",buf); }
    assert(ok);glAttachShader(p,sh);glDeleteShader(sh);
}
int main(int argc,char **argv) {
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
    auto vs=prec+file("light-phong.vert");
    auto fs=prec+"const vec4 MaterialDiffuse=vec4(0.,0.,1.,1.);\n"+file("light-phong.frag");
    fs.replace(fs.find("$DO_LIGHTS$"),11,"gl_FragColor=compute_color(vec4(0.,1.,0.,1.),vec4(.8,.8,.8,1.));");
    if(!std::strcmp(argv[2],"flat"))fs=prec+"void main(){gl_FragColor=vec4(1.);}";
    if(!std::strcmp(argv[2],"nodiv"))fs.replace(fs.find("/vertex_position.w"),18,"");
    if(!std::strcmp(argv[2],"nonorm"))
        for(size_t pos; (pos=fs.find("normalize("))!=fs.npos;)fs.erase(pos,9);
    auto p=glCreateProgram();
    attach(p,GL_VERTEX_SHADER,vs);attach(p,GL_FRAGMENT_SHADER,fs);
    glLinkProgram(p);int ok;glGetProgramiv(p,GL_LINK_STATUS,&ok);assert(ok);
    glUseProgram(p);glDrawArrays(GL_TRIANGLES,0,3);
    assert(glGetError()==GL_NO_ERROR);
    std::printf("COMPILED %s %s %s\n",renderer,argv[1],argv[2]);
}
