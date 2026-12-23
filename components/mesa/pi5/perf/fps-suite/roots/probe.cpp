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
    prec+="#ifdef GL_FRAGMENT_PRECISION_HIGH\n#define HIGHP_OR_DEFAULT highp\n#else\n#define HIGHP_OR_DEFAULT\n#endif\n";
    auto vs=prec+file("light-phong.vert");
    auto fs=prec+"const vec4 MaterialDiffuse=vec4(0.,0.,1.,1.);\n"+file("light-phong.frag");
    fs.replace(fs.find("$DO_LIGHTS$"),11,"gl_FragColor=compute_color(vec4(0.,1.,0.,1.),vec4(.8,.8,.8,1.));");
    if(!std::strcmp(argv[2],"flat"))fs=prec+"void main(){gl_FragColor=vec4(1.);}";
    if(!std::strcmp(argv[2],"nodiv"))fs.replace(fs.find("/vertex_position.w"),18,"");
    if(!std::strcmp(argv[2],"nonorm"))
        for(size_t pos; (pos=fs.find("normalize("))!=fs.npos;)fs.erase(pos,9);
    std::string name=argv[2];
    if(name=="terrain" || name=="light-refract" || name=="shadow" ||
       name=="ideas-logo" || name=="jellyfish" || name=="bump-normals" ||
       name=="desktop" || name=="pulsar" || name=="light-basic") {
        vs=prec+file((name+".vert").c_str());
        fs=prec+file(name=="pulsar" || name=="light-basic" ? "light-basic-tex.frag" : (name+".frag").c_str());
    } else if(name=="effect2d") {
        vs=prec+file("effect-2d.vert");
        fs=prec+file("effect-2d-convolution.frag");
        std::string body="result=vec4(0.);\n";
        // Default 3x3 identity kernel from scene-effect-2d.cpp.
        for (int y=-1;y<=1;++y) for (int x=-1;x<=1;++x) {
            auto scale=x==0 && y==0 ? "1.0" : "0.0";
            body+="result+=texture2D(Texture0,TextureCoord+vec2("+std::to_string(x)+
                  ".0/1920.0,"+std::to_string(y)+".0/1080.0))*"+scale+";\n";
        }
        const std::string marker="$CONVOLUTION$";
        fs.replace(fs.find(marker),marker.size(),body);
    } else {
        assert(name=="full" || name=="nodiv" || name=="nonorm" || name=="flat");
    }
    GLuint tex;
    const std::string light="const vec4 LightSourcePosition=vec4(0.,1.,0.,1.);\n";
    const std::string mat="const vec4 MaterialDiffuse=vec4(0.,0.,1.,1.);\n";
    if(name=="light-refract") fs=prec+light+"const float RefractiveIndex=0.66;\n"+file("light-refract.frag");
    if(name=="bump-normals") fs=prec+light+"const vec3 LightSourceHalfVector=vec3(0.,1.,1.);\n"+file("bump-normals.frag");
    if(name=="shadow" || name=="light-basic") vs=prec+light+mat+file((name+".vert").c_str());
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
