// SPDX-License-Identifier: MIT
// Off-device only. Link live interfaces without creating a framebuffer.
#define GL_GLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

#define CHECK(c)                                                                                 \
    do {                                                                                         \
        if (!(c)) {                                                                              \
            std::fprintf(stderr, "REFUSED %d %s\n", __LINE__, #c);                               \
            std::exit(2);                                                                        \
        }                                                                                        \
    } while (0)
using std::string;
struct Limit {
    GLenum token;
    const char *name;
};
#define STAGE(S, N)                                                                              \
    {GL_MAX_TESS_##S##_INPUT_COMPONENTS, "gl_MaxTess" #N "InputComponents"},                     \
        {GL_MAX_TESS_##S##_OUTPUT_COMPONENTS, "gl_MaxTess" #N "OutputComponents"},               \
        {GL_MAX_TESS_##S##_ATOMIC_COUNTERS, "gl_MaxTess" #N "AtomicCounters"},                   \
        {GL_MAX_TESS_##S##_ATOMIC_COUNTER_BUFFERS, "gl_MaxTess" #N "AtomicCounterBuffers"},      \
        {GL_MAX_TESS_##S##_TEXTURE_IMAGE_UNITS, "gl_MaxTess" #N "TextureImageUnits"},            \
        {GL_MAX_TESS_##S##_IMAGE_UNIFORMS, "gl_MaxTess" #N "ImageUniforms"},                     \
        {GL_MAX_TESS_##S##_UNIFORM_COMPONENTS, "gl_MaxTess" #N "UniformComponents"}
static constexpr Limit limits[] = {
    STAGE(CONTROL, Control),
    STAGE(EVALUATION, Evaluation),
    {GL_MAX_TESS_GEN_LEVEL, "gl_MaxTessGenLevel"},
    {GL_MAX_TESS_PATCH_COMPONENTS, "gl_MaxTessPatchComponents"},
    {GL_MAX_TESS_CONTROL_TOTAL_OUTPUT_COMPONENTS, "gl_MaxTessControlTotalOutputComponents"}};
static void add(GLuint p, GLenum stage, const string &src) {
    GLuint s = glCreateShader(stage);
    const char *text = src.c_str();
    glShaderSource(s, 1, &text, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024]{};
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "%s\n", log);
    }
    CHECK(ok);
    glAttachShader(p, s);
    glDeleteShader(s);
}
static bool link(GLuint p) {
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(glGetError() == GL_NO_ERROR);
    return ok;
}
// Uniform initializers expose each compiler constant without a GPU dispatch.
static void builtins() {
    string src = "#version 460 core\nlayout(local_size_x=1) in;layout(std430,binding=0) buffer B "
                 "{int v[];};\n";
    string body = "void main(){";
    int i = 0;
    for (auto &l : limits) {
        auto n = std::to_string(i++);
        src += "uniform int x" + n + "=" + l.name + ";\n";
        body += "v[" + n + "]=x" + n + ";";
    }
    GLuint p = glCreateProgram();
    add(p, GL_COMPUTE_SHADER, src + body + "}");
    CHECK(link(p));
    i = 0;
    for (auto &l : limits) {
        GLint value = -1, api = -1;
        auto name = "x" + std::to_string(i++);
        auto loc = glGetUniformLocation(p, name.c_str());
        CHECK(loc >= 0);
        glGetUniformiv(p, loc, &value);
        glGetIntegerv(l.token, &api);
        std::printf("BUILTIN %s initial=%d api=%d\n", l.name, value, api);
        CHECK(glGetError() == GL_NO_ERROR && value == api && api >= 0);
    }
    glDeleteProgram(p);
}
static void boundary(const string &version, int edge, int width) {
    string output, input, write, sum;
    // Keep the producer stage live. Passing through pure uniforms lets
    // the linker move every read across the interface and drop the IO.
    const string lane = edge == 0   ? "float(gl_VertexID)"
                        : edge == 1 ? "float(gl_PrimitiveID)"
                                    : "gl_TessCoord.x";
    for (int i = 0; i < width; ++i) {
        auto n = std::to_string(i);
        output += "out highp vec4 v" + n + (edge == 1 ? "[];" : ";");
        input += "in highp vec4 v" + n + (edge == 2 ? ";" : "[];");
        write += "v" + n + (edge == 1 ? "[gl_InvocationID]" : "") + "=floor(seed[" + n + "]+" +
                 lane + "+payload[" + n + "]);";
        sum += "+abs(gain[" + n + "]+v" + n + (edge == 2 ? "" : "[0]") + ")";
    }
    input += "uniform highp vec4 gain[" + std::to_string(width) + "];";
    output += "layout(std430,binding=0) readonly buffer Data {highp vec4 payload[];};";
    output += "uniform highp vec4 seed[" + std::to_string(width) + "];";
    string vs = version, tc = version + "layout(vertices=1) out;",
           te = version + "layout(triangles,equal_spacing,ccw) in;",
           fs = version + "layout(location=0) out highp vec4 color;";
    vs += (edge == 0 ? output : "") + "void main(){" + (edge == 0 ? write : "") + "}";
    tc += (edge == 0   ? input
           : edge == 1 ? output
                       : "") +
          "void main(){" + (edge == 1 ? write : "") +
          "gl_TessLevelOuter[0]=gl_TessLevelOuter[1]=gl_TessLevelOuter[2]=gl_TessLevelInner[0]=1."
          "0" +
          (edge == 0 ? " + dot(vec4(1.0),vec4(0.0)" + sum + ")" : "") + ";}";
    te += (edge == 1   ? input
           : edge == 2 ? output
                       : "") +
          "void main(){" + (edge == 2 ? write : "") + "gl_Position=vec4(1.0)" +
          (edge == 1 ? sum : "") + ";}";
    fs +=
        (edge == 2 ? input : "") + "void main(){color=vec4(1.0)" + (edge == 2 ? sum : "") + ";}";
    GLuint p = glCreateProgram();
    add(p, GL_VERTEX_SHADER, vs);
    add(p, GL_TESS_CONTROL_SHADER, tc);
    add(p, GL_TESS_EVALUATION_SHADER, te);
    add(p, GL_FRAGMENT_SHADER, fs);
    const bool ok = link(p);
    char msg[512]{};
    glGetProgramInfoLog(p, sizeof msg, nullptr, msg);
    msg[std::strcspn(msg, "\r\n")] = 0;
    if (ok) {
        for (string name : {"seed", "gain"})
            CHECK(glGetUniformLocation(
                      p, (name + "[" + std::to_string(width - 1) + "]").c_str()) >= 0);
    }
    std::printf("EDGE %d vec4=%d linked=%d%s%s\n", edge, width, int(ok), msg[0] ? " " : "", msg);
    glDeleteProgram(p);
    CHECK(glGetError() == GL_NO_ERROR);
}
int main(int argc, char **argv) {
    alarm(20);
    CHECK(argc == 2 && access("/dev/dri", F_OK) != 0 && errno == ENOENT);
    for (auto key :
         {"MESA_GL_VERSION_OVERRIDE", "MESA_GLES_VERSION_OVERRIDE", "MESA_GLSL_VERSION_OVERRIDE",
          "MESA_EXTENSION_OVERRIDE", "MESA_NO_ERROR", "MESA_SHADER_READ_PATH", "LD_AUDIT"})
        CHECK(!std::getenv(key));
    const bool es = !std::strcmp(argv[1], "es");
    CHECK(es || !std::strcmp(argv[1], "gl"));
    auto preload = std::getenv("LD_PRELOAD");
    if (preload)
        CHECK(std::strstr(preload, "/libv3d_noop_drm_shim.so"));
    auto d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    CHECK(d && eglInitialize(d, nullptr, nullptr));
    CHECK(eglBindAPI(es ? EGL_OPENGL_ES_API : EGL_OPENGL_API));
    EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                      es ? EGL_OPENGL_ES3_BIT : EGL_OPENGL_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint count = 0;
    CHECK(eglChooseConfig(d, attrs, &cfg, 1, &count) && count == 1);
    EGLint attr[] = {EGL_CONTEXT_MAJOR_VERSION,
                     es ? 3 : 4,
                     EGL_CONTEXT_MINOR_VERSION,
                     es ? 2 : 6,
                     EGL_CONTEXT_OPENGL_PROFILE_MASK,
                     EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                     EGL_NONE};
    if (es)
        attr[4] = EGL_NONE;
    auto ctx = eglCreateContext(d, cfg, nullptr, attr);
    CHECK(ctx && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx));
    auto r = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    CHECK(r &&
          string(r) ==
              (preload ? "V3D 7.1.10.2"
                       : "zink Vulkan 1.4(llvmpipe (LLVM 19.1.7, 128 bits) (MESA_LLVMPIPE))"));
    std::printf("CONTEXT %s %s %s\n", r, glGetString(GL_VERSION),
                glGetString(GL_SHADING_LANGUAGE_VERSION));
    if (!es)
        builtins();
    for (int edge : {0, 1, 2})
        for (int w : {8, 15, 16, 17, 31, 32})
            boundary(es ? "#version 320 es\nprecision highp float;\n" : "#version 460 core\n",
                     edge, w);
    CHECK(eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    CHECK(eglDestroyContext(d, ctx) && eglTerminate(d));
    std::puts("LINK_SCAN_COMPLETE");
}
