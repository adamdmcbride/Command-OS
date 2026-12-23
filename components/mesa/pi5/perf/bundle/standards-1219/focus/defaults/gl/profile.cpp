// SPDX-License-Identifier: MIT
// ARM64 M5 guest only. No draws or device access.
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <link.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr GLenum qcom = 0x8c96;
constexpr GLenum core = GL_TEXTURE_LOD_BIAS;
unsigned checks;
void require(bool ok, const char *where) {
    if (!ok) {
        std::fprintf(stderr,"PROFILE_REFUSED %s checks=%u\n", where, checks);
        std::exit(1);
    }
}
void expect(GLenum want, const char *where) {
    const GLenum got = glGetError();
    if (got != want) {
        std::fprintf(stderr,"PROFILE_ERROR %s got=%x want=%x\n",where,got,want);
        std::exit(1);
    }
    require(glGetError()==GL_NO_ERROR, "extra GL error");
    ++checks;
}
void providers(const char *gallium, const char *vendor) {
    struct Match {
        const char *names[2];
        unsigned count[2];
    } match{{gallium, vendor},{0,0}};
    dl_iterate_phdr([](dl_phdr_info *info, size_t, void *p) {
        auto &m = *static_cast<Match *>(p);
        const char *file = info->dlpi_name;
        if (!file || !file[0]) return 0;
        const char *base = std::strrchr(file, '/');
        base = base ? base+1 : file;
        int i;
        if (!std::strncmp(base,"libgallium",10)) i=0;
        else if (!std::strncmp(base,"libEGL_mesa",11)) i=1;
        else return 0;
        struct stat a{}, b{};
        require(!stat(file,&a) && !stat(m.names[i],&b) &&
                S_ISREG(a.st_mode) && a.st_dev==b.st_dev && a.st_ino==b.st_ino,
                "wrong loaded object");
        ++m.count[i];
        return 0;
    },&match);
    require(match.count[0]==1 && match.count[1]==1,"provider count");
}
void identity(bool es) {
    GLint major=0,minor=0,n=0,mask=0;
    glGetIntegerv(GL_MAJOR_VERSION,&major);
    glGetIntegerv(GL_MINOR_VERSION,&minor);
    if (!es) glGetIntegerv(GL_CONTEXT_PROFILE_MASK,&mask);
    glGetIntegerv(GL_NUM_EXTENSIONS,&n);
    unsigned found=0;
    for (GLint i=0;i<n;++i) {
        auto name=reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS,i));
        require(name,"extension name");
        found += !std::strcmp(name,"GL_QCOM_texture_lod_bias");
    }
    auto renderer=reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    auto version=reinterpret_cast<const char *>(glGetString(GL_VERSION));
    expect(GL_NO_ERROR,"identity");
    require(renderer && !std::strcmp(renderer,"V3D 7.1.10.2"),"renderer");
    require(version && std::strstr(version,"Mesa 27.0.0-devel (git-5040b58efe)"),"Mesa");
    require(es ? (major==3 && minor==2 && !std::strncmp(version,"OpenGL ES ",10)) :
                 (major==4 && minor==6 && mask==GL_CONTEXT_CORE_PROFILE_BIT),"profile");
    require(n>0 && found==unsigned(es),"QCOM extension scope");
    std::printf("PROFILE %s qcom=%u\n",version,found);
}
void state(GLuint sampler,GLenum key,GLfloat s,GLfloat t) {
    GLfloat a=17,b=17;
    glGetSamplerParameterfv(sampler,key,&a);
    expect(GL_NO_ERROR,"read sampler");
    glGetTexParameterfv(GL_TEXTURE_2D,key,&b);
    expect(GL_NO_ERROR,"read texture");
    require(a==s && b==t,"state mismatch");
}
struct Profile {
    bool es;
    EGLContext ctx=EGL_NO_CONTEXT;
    GLuint sampler=0,texture=0;
    GLenum key() const { return es ? qcom : core; }
    void bind(EGLDisplay d) {
        const EGLenum api=es ? EGL_OPENGL_ES_API : EGL_OPENGL_API;
        require(eglBindAPI(api) && eglQueryAPI()==api,"client API");
        if (!ctx) {
            const EGLint gl[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,6,
                EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
            const EGLint gles[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,2,EGL_NONE};
            ctx=eglCreateContext(d,EGL_NO_CONFIG_KHR,EGL_NO_CONTEXT,es?gles:gl);
        }
        require(ctx && eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,ctx) &&
                eglGetCurrentContext()==ctx,"context");
        EGLint type=0;
        require(eglQueryContext(d,ctx,EGL_CONTEXT_CLIENT_TYPE,&type) &&
                EGLenum(type)==api,"context API");
        identity(es);
    }
    void setup() {
        glGenSamplers(1,&sampler);
        glGenTextures(1,&texture);
        glBindTexture(GL_TEXTURE_2D,texture);
        expect(GL_NO_ERROR,"objects");
        require(sampler && texture,"names");
        state(sampler,key(),0,0);
        glTexParameterf(GL_TEXTURE_2D,key(),-0.5f);
        glSamplerParameterf(sampler,key(),1.25f);
        expect(GL_NO_ERROR,"legal bias");
        state(sampler,key(),1.25f,-0.5f);
        const GLenum other=es?core:qcom;
        glTexParameterf(GL_TEXTURE_2D,other,0);
        expect(GL_INVALID_ENUM,"texture wrong profile");
        GLfloat v=17;
        glGetTexParameterfv(GL_TEXTURE_2D,other,&v);
        expect(GL_INVALID_ENUM,"texture query wrong profile");
        require(v==17,"texture destination");
        state(sampler,key(),1.25f,-0.5f);
        glSamplerParameterf(0,qcom,0);
        expect(GL_INVALID_OPERATION,"object validation first");
    }
    void finish(EGLDisplay d) {
        state(sampler,key(),1.25f,-0.5f);
        glDeleteSamplers(1,&sampler);
        glDeleteTextures(1,&texture);
        expect(GL_NO_ERROR,"delete");
        require(eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT) &&
                eglDestroyContext(d,ctx),"destroy");
    }
};
void desktop_aliases(GLuint s,bool parent) {
    const GLenum result=parent ? GL_NO_ERROR : GL_INVALID_ENUM;
    // Use different values from the legal setting to expose silent writes.
    const GLint i=2;
    const GLuint u=2;
    const GLfloat f=2;
    for (int k=0;k<6;++k) {
        switch(k) {
        case 0: glSamplerParameterf(s,qcom,f); break;
        case 1: glSamplerParameteri(s,qcom,i); break;
        case 2: glSamplerParameteriv(s,qcom,&i); break;
        case 3: glSamplerParameterfv(s,qcom,&f); break;
        case 4: glSamplerParameterIiv(s,qcom,&i); break;
        case 5: glSamplerParameterIuiv(s,qcom,&u); break;
        }
        expect(result,"sampler write alias");
        state(s,core,parent ? f : 1.25f,-0.5f);
        glSamplerParameterf(s,core,1.25f);
        expect(GL_NO_ERROR,"restore");
    }
    glSamplerParameterf(s,core,2);
    expect(GL_NO_ERROR,"query seed");
    GLint a=17,b=17;
    GLfloat c=17;
    GLuint d=17;
    glGetSamplerParameteriv(s,qcom,&a);
    expect(result,"iv");
    glGetSamplerParameterIiv(s,qcom,&b);
    expect(result,"Iiv");
    glGetSamplerParameterfv(s,qcom,&c);
    expect(result,"fv");
    glGetSamplerParameterIuiv(s,qcom,&d);
    expect(result,"Iuiv");
    const int want=parent ? 2 : 17;
    require(a==want && b==want && c==want && d==unsigned(want),"query destination");
    glSamplerParameterf(s,core,1.25f);
    expect(GL_NO_ERROR,"restore query seed");
}
}
int main(int argc,char **argv) {
    require(argc==4 && (!std::strcmp(argv[1],"parent") || !std::strcmp(argv[1],"fixed")),
            "usage: profile parent|fixed /path/libgallium /path/libEGL_mesa");
    require(access("/dev/dri",F_OK)<0 && errno==ENOENT,"no DRM devices");
    const char *shim=std::getenv("LD_PRELOAD");
    require(shim && std::strstr(shim,"libv3d_noop_drm_shim.so"),"no-device shim");
    for (const char *v : {"MESA_GL_VERSION_OVERRIDE","MESA_GLES_VERSION_OVERRIDE",
         "MESA_GLSL_VERSION_OVERRIDE","MESA_EXTENSION_OVERRIDE","MESA_NO_ERROR",
         "MESA_LOADER_DRIVER_OVERRIDE","GALLIUM_DRIVER","LIBGL_ALWAYS_SOFTWARE",
         "DISPLAY","WAYLAND_DISPLAY","V3D_DEBUG","V3D_16K_POINT","V3D_FAIL_BO"})
        require(!std::getenv(v),v);
    EGLDisplay d=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
    EGLint major=0,minor=0;
    require(d && eglInitialize(d,&major,&minor) && major==1 && minor==5,"EGL 1.5");
    Profile gl{false},es{true};
    gl.bind(d);
    providers(argv[2],argv[3]);
    gl.setup();
    desktop_aliases(gl.sampler,!std::strcmp(argv[1],"parent"));
    es.bind(d);
    providers(argv[2],argv[3]);
    es.setup();
    gl.bind(d);
    gl.finish(d);
    es.bind(d);
    es.finish(d);
    require(eglTerminate(d) && eglReleaseThread(),"terminate");
    std::printf("PROFILE_PASS mode=%s checks=%u writes=6 queries=4 contexts=2 binds=4 draws=0\n",
                argv[1],checks);
}
