// SPDX-License-Identifier: MIT
// Off-device compiler check. Never count shader compilation as GPU execution.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

static void require(bool ok, const char *where) {
    if (!ok) {
        std::fprintf(stderr, "error %s GL=%#x EGL=%#x\n", where, glGetError(), eglGetError());
        std::exit(2);
    }
}
static unsigned accept, reject, wrong;

static void compile(const std::string &label, const std::string &source, bool expected) {
    auto shader = glCreateShader(GL_COMPUTE_SHADER);
    const char *text = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!!compiled != expected) {
        char reason[600] = {};
        glGetShaderInfoLog(shader, sizeof reason, nullptr, reason);
        std::fprintf(stderr, "unexpected %s compiled=%d %s\n", label.c_str(), compiled, reason);
        ++wrong;
    }
    if (compiled) {
        GLuint p = glCreateProgram();
        glAttachShader(p, shader);
        glLinkProgram(p);
        GLint linked = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &linked);
        require(linked && glGetUniformLocation(p, "s") >= 0, label.c_str());
        glDeleteProgram(p);
        ++accept;
    } else ++reject;
    glDeleteShader(shader);
    require(glGetError() == GL_NO_ERROR, label.c_str());
}

int main(int argc, char **argv) {
    require(argc == 2 && access("/dev/dri", F_OK) < 0 && errno == ENOENT, "offline only");
    const bool updated = !std::strcmp(argv[1], "updated");
    require(updated || !std::strcmp(argv[1], "parent"), "mode");
    auto d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    require(d != EGL_NO_DISPLAY && eglInitialize(d, nullptr, nullptr), "display");
    require(eglBindAPI(EGL_OPENGL_ES_API), "api");
    const EGLint attr[] = {EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_NONE};
    EGLConfig cfg{};
    EGLint n{};
    require(eglChooseConfig(d, attr, &cfg, 1, &n) && n == 1, "config");
    const EGLint ctx[] = {EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,2,EGL_NONE};
    auto c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ctx);
    require(c != EGL_NO_CONTEXT && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c), "context");
    auto renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    auto version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    require(renderer && std::strstr(renderer,"V3D 7.1.10.2") && version &&
            std::strstr(version,"OpenGL ES 3.2"), "identity");
    glGetIntegerv(GL_NUM_EXTENSIONS,&n);
    unsigned found=0;
    for (int i=0;i<n;++i) {
        auto ext=reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS,i));
        if (!std::strcmp(ext, "GL_EXT_shader_texture_samples")) ++found;
    }
    std::printf("ES renderer=%s version=%s listed=%u\n",renderer,version,found);
    if (found != unsigned(updated)) ++wrong;
    const std::string ext="#extension GL_EXT_shader_texture_samples : require\n";
    const std::string oes="#extension GL_OES_texture_storage_multisample_2d_array : require\n";
    for (auto ver : {310,320}) {
        const auto header = "#version "+std::to_string(ver)+" es\n";
        for (const std::string sign : {"","i","u"}) {
            for (bool array : {false,true}) {
                const auto prefix = header + (array && ver == 310 ? oes : "");
                const auto label = std::to_string(ver)+" "+sign+"sampler2DMS"+(array ? "Array" : "");
                const auto decl = "layout(local_size_x=1) in;layout(std430,binding=0) buffer B{int x;};"
                    "uniform highp "+sign+"sampler2DMS"+(array ? "Array" : "")+" s;\n";
                const auto code = decl+"void main(){lowp int y=textureSamples(s);x=y;}\n";
                compile(label+" control",prefix+decl+"void main(){x=textureSize(s).x;}",true);
                compile(label+" default",prefix+code,false);
                compile(label+" enabled",prefix+ext+code,updated);
                compile(label+" macro",prefix+ext+"#if GL_EXT_shader_texture_samples != 1\n#error missing\n#endif\n"+code,updated);
                compile(label+" disabled",prefix+ext+"#extension GL_EXT_shader_texture_samples : disable\n"+code,false);
                if (array && ver == 310) compile(label+" no OES",header+ext+code,false);
            }
        }
        const auto block=header+ext+"layout(local_size_x=1) in;layout(std430,binding=0) buffer B{int x;};";
        compile("non multisample",block+"uniform highp sampler2D s;void main(){x=textureSamples(s);}",false);
        compile("image query",block+"layout(r32i) uniform readonly highp iimage2D s;void main(){x=imageSamples(s);}",false);
    }
    std::printf("COMPILE accepted=%u rejected=%u mismatches=%u\n",accept,reject,wrong);
    require(eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT) &&
            eglDestroyContext(d,c) && eglTerminate(d), "cleanup");
    return wrong || accept+reject!=67;
}
