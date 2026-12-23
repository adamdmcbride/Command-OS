// SPDX-License-Identifier: MIT
// ES 3.2 EXT_draw_transform_feedback. The V3D shim records commands only.
// The independent llvmpipe reference checks captured data and untouched words.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

static unsigned checks, rejected;
static void require(bool ok, const char *label) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s gl=%#x egl=%#x\n", label, glGetError(), eglGetError());
        std::exit(2);
    }
}
static void check(const char *label, GLenum expected = GL_NO_ERROR) {
    const auto error = glGetError();
    if (error != expected)
        std::fprintf(stderr, "%s got=%#x expected=%#x\n", label, error, expected);
    require(error == expected && glGetError() == GL_NO_ERROR, label);
    ++checks;
    rejected += expected != GL_NO_ERROR;
}
static GLuint program(bool desktop) {
    GLuint p = glCreateProgram();
    for (GLenum stage : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        const std::string header = desktop ? "#version 430 core\n" :
            "#version 320 es\nprecision highp float; precision highp int;\n";
        const std::string source = header + (stage == GL_VERTEX_SHADER ?
            "flat out uint value; void main(){gl_Position=vec4(0,0,0,1);gl_PointSize=1.;"
            "value=0xabc00000u+uint(gl_InstanceID)*256u+uint(gl_VertexID);}" :
            "out vec4 color; void main(){color=vec4(1.);}");
        const char *text = source.c_str();
        GLuint shader = glCreateShader(stage);
        glShaderSource(shader, 1, &text, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        char message[512]{};
        if (!ok) glGetShaderInfoLog(shader, sizeof(message), nullptr, message);
        require(ok, message);
        glAttachShader(p, shader);
        glDeleteShader(shader);
    }
    const char *varying = "value";
    glTransformFeedbackVaryings(p, 1, &varying, GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(p);
    GLint linked = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &linked);
    char message[512]{};
    if (!linked) glGetProgramInfoLog(p, sizeof(message), nullptr, message);
    require(linked, message);
    return p;
}
static unsigned verified;
static constexpr unsigned sentinel = 0x77777777;
using Data = std::array<GLuint,32>;
static void verify(GLuint buffer, unsigned count, unsigned instances) {
    glBindBuffer(GL_COPY_READ_BUFFER, buffer);
    const auto *words = static_cast<const GLuint *>(
        glMapBufferRange(GL_COPY_READ_BUFFER, 0, sizeof(Data), GL_MAP_READ_BIT));
    require(words, "map");
    for (unsigned i=0;i<Data{}.size();++i) {
        const auto expected = i<count*instances ? 0xabc00000u+256*(i/count)+i%count : sentinel;
        if (words[i]!=expected)
            std::fprintf(stderr, "word %u actual=%08x expected=%08x\n", i, words[i], expected);
        require(words[i]==expected, "readback");
        ++verified;
    }
    require(glUnmapBuffer(GL_COPY_READ_BUFFER), "unmap");
    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    check("readback");
}
int main(int argc, char **argv) {
    require(argc==2 && access("/dev/dri", F_OK)<0 && errno==ENOENT, "offline only");
    const std::string mode = argv[1];
    const bool desktop = mode=="reference";
    const bool pixels = desktop || mode=="software-es";
    const bool listed = !desktop && mode!="parent";
    require(pixels || mode=="updated" || mode=="parent", "mode");
    auto d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,nullptr,nullptr);
    require(d!=EGL_NO_DISPLAY && eglInitialize(d,nullptr,nullptr), "display");
    require(eglBindAPI(desktop ? EGL_OPENGL_API : EGL_OPENGL_ES_API), "api");
    const EGLint attr[] = {EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,
                           desktop ? EGL_OPENGL_BIT : EGL_OPENGL_ES3_BIT,EGL_NONE};
    EGLConfig cfg{};
    EGLint n{};
    require(eglChooseConfig(d,attr,&cfg,1,&n) && n==1, "config");
    const EGLint ctx[] = {EGL_CONTEXT_MAJOR_VERSION,desktop?4:3,
                          EGL_CONTEXT_MINOR_VERSION,desktop?3:2,EGL_NONE};
    auto c = eglCreateContext(d,cfg,EGL_NO_CONTEXT,ctx);
    const EGLint size[] = {EGL_WIDTH,4,EGL_HEIGHT,4,EGL_NONE};
    auto surface = eglCreatePbufferSurface(d,cfg,size);
    require(c!=EGL_NO_CONTEXT && surface!=EGL_NO_SURFACE && eglMakeCurrent(d,surface,surface,c), "context");
    auto renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    auto version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    require(renderer && version && std::strstr(renderer,pixels?"llvmpipe":"V3D 7.1.10.2") &&
            (desktop || std::strstr(version,"OpenGL ES 3.2")), "identity");
    glGetIntegerv(GL_NUM_EXTENSIONS,&n);
    unsigned found = 0;
    for (int i=0;i<n;++i) {
        const auto *ext = reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS,i));
        require(ext,"extension");
        found += !std::strcmp(ext,"GL_EXT_draw_transform_feedback");
    }
    std::printf("renderer=%s version=%s listed=%u\n",renderer,version,found);
    require(found==unsigned(listed), "extension list");
    GLuint vao{}, objects[2]{}, buffers[2]{};
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    GLuint p = program(desktop);
    glUseProgram(p);
    glEnable(GL_RASTERIZER_DISCARD);
    glGenBuffers(2,buffers);
    glGenTransformFeedbacks(2,objects);
    Data initial{};
    initial.fill(sentinel);
    auto prepare = [&](unsigned index) {
        glBindTransformFeedback(GL_TRANSFORM_FEEDBACK,objects[index]);
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buffers[index]);
        glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER,sizeof(Data),initial.data(),GL_DYNAMIC_READ);
        glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,buffers[index]);
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,0);
        check("prepare");
    };
    auto capture = [&](unsigned count) {
        prepare(0);
        glBeginTransformFeedback(GL_POINTS);
        glDrawArrays(GL_POINTS,0,count);
        glEndTransformFeedback();
        check("capture");
        if (pixels) verify(buffers[0],count,1);
    };
    prepare(0);
    using Draw = void (APIENTRY *)(GLenum,GLuint);
    using Multi = void (APIENTRY *)(GLenum,GLuint,GLsizei);
    auto draw = reinterpret_cast<Draw>(eglGetProcAddress(desktop ?
        "glDrawTransformFeedback":"glDrawTransformFeedbackEXT"));
    auto multi = reinterpret_cast<Multi>(eglGetProcAddress(desktop ?
        "glDrawTransformFeedbackInstanced":"glDrawTransformFeedbackInstancedEXT"));
    if (listed || desktop) {
        require(draw && multi,"entry points");
        draw(GL_POINTS,objects[0]); check("never ended",GL_INVALID_OPERATION);
        multi(GL_POINTS,objects[0],1); check("never ended instanced",GL_INVALID_OPERATION);
        draw(GL_POINTS,~0u); check("unknown",GL_INVALID_VALUE);
        multi(GL_POINTS,~0u,2); check("unknown instanced",GL_INVALID_VALUE);
    }
    capture(5);
    unsigned calls = 0;
    if (listed || desktop) {
        multi(GL_POINTS,objects[0],-1); check("negative",GL_INVALID_VALUE);
        draw(0xffffu,objects[0]); check("bad mode",GL_INVALID_ENUM);
        auto replay = [&](unsigned count, int instances) {
            prepare(1);
            glBeginTransformFeedback(GL_POINTS);
            if (instances<0) draw(GL_POINTS,objects[0]);
            else multi(GL_POINTS,objects[0],instances);
            check("replay");
            glEndTransformFeedback();
            check("end");
            if (pixels) verify(buffers[1],count,instances<0?1:instances);
            ++calls;
        };
        replay(5,-1);
        replay(5,3);
        replay(5,0);
        // While the source is active, replay consumes its previous completed count.
        prepare(0);
        glBeginTransformFeedback(GL_POINTS);
        multi(GL_POINTS,objects[0],2);
        check("active source");
        glEndTransformFeedback();
        check("active end");
        if (pixels) verify(buffers[0],5,2);
        ++calls;
        replay(10,-1);
        capture(2);
        replay(2,4);
        capture(0);
        replay(0,1);
        require(calls==7 && rejected==6 && (!pixels || verified==320), "case totals");
    }
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK,0);
    glDeleteTransformFeedbacks(2,objects);
    glDeleteBuffers(2,buffers);
    glDeleteVertexArrays(1,&vao);
    glUseProgram(0);
    glDeleteProgram(p);
    glFinish();
    check("cleanup");
    require(eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT) &&
            eglDestroySurface(d,surface) && eglDestroyContext(d,c) && eglTerminate(d), "cleanup EGL");
    std::printf("PASS mode=%s calls=%u errors_checked=%u api_checks=%u readback_words=%u\n",
                mode.c_str(),calls,rejected,checks,verified);
}
