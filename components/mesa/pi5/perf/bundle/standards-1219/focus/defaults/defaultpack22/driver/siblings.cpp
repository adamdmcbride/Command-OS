// SPDX-License-Identifier: MIT
// One EGL display, two unshared GL contexts. No driver or capability overrides.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <unistd.h>

static void check(bool ok, const char *what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s egl=%#x gl=%#x\n", what, eglGetError(), glGetError());
        std::exit(2);
    }
}
using Storage = void (APIENTRY *)(GLenum, void *, const GLint *);
using Replay = void (APIENTRY *)(GLenum, GLuint);
using Multi = void (APIENTRY *)(GLenum, GLuint, GLsizei);
constexpr int w = 7, h = 5;
using Bytes = std::array<GLubyte, 4*w*h>;
static unsigned reads, errors, switches;
static void glCheck(GLenum expected, const char *what) {
    const GLenum got = glGetError();
    if (got != expected) std::fprintf(stderr, "got=%#x expected=%#x\n", got, expected);
    check(got == expected && glGetError() == GL_NO_ERROR, what);
    errors += expected != GL_NO_ERROR;
}
static void readTexture(GLuint name, const Bytes &expected) {
    GLuint f{};
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, name, 0);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "attachment");
    Bytes got{};
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, got.data());
    glDeleteFramebuffers(1, &f);
    glCheck(GL_NO_ERROR, "readback");
    check(got == expected, "shared pixel payload");
    ++reads;
}

int main(int argc, char **argv) {
    std::setbuf(stdout, nullptr);
    check(argc == 2 && access("/dev/dri", F_OK) == -1 && errno == ENOENT, "offline only");
    for (auto key : {"MESA_GL_VERSION_OVERRIDE", "MESA_GLES_VERSION_OVERRIDE",
                     "MESA_GLSL_VERSION_OVERRIDE", "MESA_EXTENSION_OVERRIDE"})
        check(!std::getenv(key), key);
    auto mode = [&](const char *s) { return !std::strcmp(argv[1], s); };
    const bool pixels = mode("software") || mode("software-updated");
    const bool feedback = mode("feedback") || mode("updated") || mode("software-updated");
    const int width = mode("wide") || mode("updated") ? 128 : 64;
    check(pixels || mode("parent") || mode("wide") || feedback, "argument");

    auto d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    EGLint major{}, minor{}, n{};
    check(d && eglInitialize(d, &major, &minor) && major == 1 && minor == 5, "EGL 1.5");
    const EGLint cfg[]{EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                       EGL_OPENGL_BIT | EGL_OPENGL_ES3_BIT, EGL_NONE};
    EGLConfig config{};
    check(eglChooseConfig(d, cfg, &config, 1, &n) && n == 1, "combined config");
    const EGLint desktop[]{EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, pixels ? 5 : 6,
                           EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    const EGLint mobile[]{EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    EGLContext ctx[2]{};
    auto api = [](int es) { return es ? EGL_OPENGL_ES_API : EGL_OPENGL_API; };
    for (int es : {0, 1}) {
        check(eglBindAPI(api(es)), "create API");
        ctx[es] = eglCreateContext(d, config, EGL_NO_CONTEXT, es ? mobile : desktop);
        check(ctx[es], "context");
    }
    auto bind = [&](int es) {
        check(eglBindAPI(api(es)) && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx[es])
              && eglGetCurrentContext() == ctx[es], "switch");
        auto renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        auto version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
        check(renderer && version && (pixels ? !std::strncmp(renderer, "llvmpipe", 8)
                                              : !std::strcmp(renderer, "V3D 7.1.10.2")), "identity");
        const bool desktopVersion = !std::strncmp(version, "4.6", 3) ||
                                    (pixels && !std::strncmp(version, "4.5", 3));
        check(es ? !std::strncmp(version, "OpenGL ES 3.2", 13) : desktopVersion, "version");
        GLint count{}, limits[4]{};
        glGetIntegerv(GL_NUM_EXTENSIONS, &count);
        int image = 0, replay = 0;
        for (int i = 0; i < count; ++i) {
            auto ext = reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS, i));
            check(ext, "name");
            image += !std::strcmp(ext, "GL_EXT_EGL_image_storage");
            replay += !std::strcmp(ext, "GL_EXT_draw_transform_feedback");
        }
        check(image == 1 && replay == (es && feedback), "context extension scope");
        int i = 0;
        for (GLenum key : {GL_MAX_TESS_CONTROL_INPUT_COMPONENTS, GL_MAX_TESS_CONTROL_OUTPUT_COMPONENTS,
                           GL_MAX_TESS_EVALUATION_INPUT_COMPONENTS, GL_MAX_TESS_EVALUATION_OUTPUT_COMPONENTS})
            glGetIntegerv(key, &limits[i++]);
        std::printf("api=%s renderer=%s version=%s replay=%d limits=%d,%d,%d,%d\n",
                    es ? "ES" : "GL", renderer, version, replay, limits[0], limits[1], limits[2], limits[3]);
        for (auto v : limits) check(pixels ? v >= 64 : v == width, "tessellation limit");
        glCheck(GL_NO_ERROR, "discovery");
        if (!es || feedback) {
            auto draw = reinterpret_cast<Replay>(eglGetProcAddress(es ? "glDrawTransformFeedbackEXT" : "glDrawTransformFeedback"));
            auto multi = reinterpret_cast<Multi>(eglGetProcAddress(es ? "glDrawTransformFeedbackInstancedEXT" : "glDrawTransformFeedbackInstanced"));
            check(draw && multi, "feedback entry points");
            draw(GL_POINTS, ~0u);
            glCheck(GL_INVALID_VALUE, "invalid object");
            multi(GL_POINTS, ~0u, 2);
            glCheck(GL_INVALID_VALUE, "invalid object instanced");
        }
        ++switches;
    };
    auto publish = [&] {
        auto f = eglCreateSync(d, EGL_SYNC_FENCE, nullptr);
        check(f != EGL_NO_SYNC, "fence");
        glFlush();
        glCheck(GL_NO_ERROR, "flush");
        return f;
    };
    auto consume = [&](EGLSync f) {
        check(eglWaitSync(d, f, 0) && eglDestroySync(d, f), "wait and release");
    };
    for (int src : {0, 1}) {
        bind(src);
        Bytes expected{};
        for (unsigned i = 0; i < expected.size(); ++i) expected[i] = (i*37 + 59*src + 11) & 255;
        GLuint from{}, to{};
        glGenTextures(1, &from);
        glBindTexture(GL_TEXTURE_2D, from);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
        if (pixels) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, expected.data());
        glCheck(GL_NO_ERROR, "source");
        const EGLAttrib attrs[]{EGL_IMAGE_PRESERVED, EGL_TRUE, EGL_NONE};
        auto image = eglCreateImage(d, ctx[src], EGL_GL_TEXTURE_2D,
                                     reinterpret_cast<EGLClientBuffer>(uintptr_t(from)), attrs);
        check(image != EGL_NO_IMAGE, "EGL 1.5 export");
        // The recording shim has no functioning native fence exporter.
        auto ready = pixels ? publish() : EGL_NO_SYNC;
        bind(!src);
        if (pixels) consume(ready);
        glGenTextures(1, &to);
        glBindTexture(GL_TEXTURE_2D, to);
        auto storage = reinterpret_cast<Storage>(eglGetProcAddress("glEGLImageTargetTexStorageEXT"));
        check(storage, "storage entry");
        storage(GL_TEXTURE_2D, image, nullptr);
        GLint immutable{};
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_IMMUTABLE_FORMAT, &immutable);
        glCheck(GL_NO_ERROR, "import");
        check(immutable == GL_TRUE, "immutable storage");
        storage(GL_TEXTURE_2D, image, nullptr);
        glCheck(GL_INVALID_OPERATION, "replace immutable storage");
        check(eglDestroyImage(d, image), "destroy handle");
        check(!eglDestroyImage(d, image) && eglGetError() == EGL_BAD_PARAMETER, "double destroy");
        ++errors;
        if (pixels) {
            readTexture(to, expected);
            auto changed = &expected[4*(w+2)];
            for (int i = 0; i < 4; ++i) changed[i] ^= 0xff;
            glTexSubImage2D(GL_TEXTURE_2D, 0, 2, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, changed);
            glCheck(GL_NO_ERROR, "sibling write");
        }
        auto done = pixels ? publish() : EGL_NO_SYNC;
        glDeleteTextures(1, &to);
        glCheck(GL_NO_ERROR, "delete import");
        bind(src);
        if (pixels) {
            consume(done);
            readTexture(from, expected);
        }
        glDeleteTextures(1, &from);
        glCheck(GL_NO_ERROR, "delete source");
    }
    check(eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT)
          && eglDestroyContext(d, ctx[0]) && eglDestroyContext(d, ctx[1]) && eglTerminate(d)
          && eglReleaseThread(), "release");
    check(switches == 6 && errors == (feedback ? 16u : 10u) && reads == (pixels ? 4u : 0u), "counts");
    std::printf("SIBLINGS_PASS mode=%s bindings=%u images=2 rejects=%u reads=%u bytes=%zu\n",
                argv[1], switches, errors, reads, reads * sizeof(Bytes));
    return std::fflush(stdout) || std::ferror(stdout);
}
