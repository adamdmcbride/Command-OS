// SPDX-License-Identifier: MIT
// Surfaceless Mesa software reference. No EGL extensions for sync operations.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
constexpr int width = 31, height = 17;
constexpr EGLTime deadline_ns = 1000000000;
constexpr EGLAttrib empty[] = {EGL_NONE};
using Frame = std::array<GLubyte, 4 * width * height>;
unsigned rejected, fences, waits, completions, reads;

void require(bool ok, const char *where) {
    if (!ok)
        throw std::runtime_error(where);
}

void expect(bool ok, EGLint expected, const char *where) {
    const EGLint actual = eglGetError();
    if (!ok || actual != expected) {
        std::fprintf(stderr, "%s return_ok=%d expected=%04x actual=%04x\n",
                     where, int(ok), expected, actual);
        throw std::runtime_error(where);
    }
    if (expected != EGL_SUCCESS) {
        require(eglGetError() == EGL_SUCCESS, "error not consumed");
        ++rejected;
    }
}

template <typename T>
T load(const char *name) {
    auto p = reinterpret_cast<T>(eglGetProcAddress(name));
    require(p != nullptr, name);
    return p;
}

struct GL {
    PFNGLGETSTRINGPROC string = load<PFNGLGETSTRINGPROC>("glGetString");
    PFNGLGETERRORPROC error = load<PFNGLGETERRORPROC>("glGetError");
    PFNGLGETINTEGERVPROC get = load<PFNGLGETINTEGERVPROC>("glGetIntegerv");
    PFNGLDISABLEPROC disable = load<PFNGLDISABLEPROC>("glDisable");
    PFNGLENABLEPROC enable = load<PFNGLENABLEPROC>("glEnable");
    PFNGLSCISSORPROC scissor = load<PFNGLSCISSORPROC>("glScissor");
    PFNGLCLEARCOLORPROC color = load<PFNGLCLEARCOLORPROC>("glClearColor");
    PFNGLCLEARPROC clear = load<PFNGLCLEARPROC>("glClear");
    PFNGLFLUSHPROC flush = load<PFNGLFLUSHPROC>("glFlush");
    PFNGLREADPIXELSPROC read = load<PFNGLREADPIXELSPROC>("glReadPixels");

    void identify(bool es) const {
        auto renderer = reinterpret_cast<const char *>(string(GL_RENDERER));
        auto version = reinterpret_cast<const char *>(string(GL_VERSION));
        GLint major{}, minor{}, mask{};
        get(GL_MAJOR_VERSION, &major);
        get(GL_MINOR_VERSION, &minor);
        if (!es)
            get(0x9126 /* GL_CONTEXT_PROFILE_MASK */, &mask);
        require(error() == GL_NO_ERROR && renderer && version, "context strings");
        std::fprintf(stderr, "%s renderer=%s version=%s\n", es ? "ES" : "GL", renderer, version);
        require(!std::strncmp(renderer, "llvmpipe", 8), "software renderer required");
        require((!std::strncmp(version, "OpenGL ES ", 10)) == es, "client API");
        require(es ? major == 3 : (mask & 1) && (major > 3 || (major == 3 && minor >= 3)),
                "ES 3 or desktop core 3.3 minimum");
        disable(GL_DITHER);
        require(error() == GL_NO_ERROR, "disable dither");
    }

    // Each direction uses different base and overlay colors so a stale frame fails.
    void paint(bool reverse, bool overlay) const {
        if (overlay) {
            enable(GL_SCISSOR_TEST);
            scissor(3, 2, 19, 11);
        }
        color(!overlay && !reverse, !overlay && reverse, overlay, 1);
        clear(GL_COLOR_BUFFER_BIT);
        if (overlay)
            disable(GL_SCISSOR_TEST);
        require(error() == GL_NO_ERROR, "clear");
    }

    void verify(bool reverse) const {
        Frame pixels;
        pixels.fill(0x7d);
        read(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        require(error() == GL_NO_ERROR, "readback");
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const bool blue = x >= 3 && x < 22 && y >= 2 && y < 13;
                const unsigned channel = blue ? 2 : (reverse ? 1 : 0);
                for (unsigned i = 0; i < 4; ++i) {
                    const unsigned expected = (i == channel || i == 3) ? 255 : 0;
                    const unsigned actual = pixels[(y * width + x) * 4 + i];
                    if (actual != expected) {
                        std::fprintf(stderr, "reverse=%d x=%d y=%d component=%u got=%u expected=%u\n",
                                     int(reverse), x, y, i, actual, expected);
                        throw std::runtime_error("pixel mismatch");
                    }
                }
            }
        }
        ++reads;
    }
};

struct Session {
    EGLDisplay d;
    EGLSurface surface;
    EGLContext gl, es;

    void bind(bool mobile) const {
        const auto context = mobile ? es : gl;
        const EGLenum api = mobile ? EGL_OPENGL_ES_API : EGL_OPENGL_API;
        expect(eglBindAPI(api), EGL_SUCCESS, "bind API");
        expect(eglMakeCurrent(d, surface, surface, context), EGL_SUCCESS, "make current");
        require(eglGetCurrentContext() == context && eglQueryAPI() == api &&
                eglGetCurrentSurface(EGL_READ) == surface &&
                eglGetCurrentSurface(EGL_DRAW) == surface, "current state");
    }

    void unbind() const {
        expect(eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT),
               EGL_SUCCESS, "release current");
        require(eglGetCurrentContext() == EGL_NO_CONTEXT, "context remains current");
    }

    EGLAttrib attr(EGLSync f, EGLint key) const {
        EGLAttrib v = -1;
        expect(eglGetSyncAttrib(d, f, key, &v), EGL_SUCCESS, "sync attribute");
        return v;
    }

    EGLSync create(bool explicit_list) const {
        EGLSync f = eglCreateSync(d, EGL_SYNC_FENCE, explicit_list ? empty : nullptr);
        expect(f != EGL_NO_SYNC, EGL_SUCCESS, "create fence");
        require(attr(f, EGL_SYNC_TYPE) == EGL_SYNC_FENCE &&
                attr(f, EGL_SYNC_CONDITION) == EGL_SYNC_PRIOR_COMMANDS_COMPLETE, "fence properties");
        ++fences;
        return f;
    }

    void server(EGLSync f) const {
        expect(eglWaitSync(d, f, 0), EGL_SUCCESS, "server wait");
        ++waits;
    }

    void complete(EGLSync f, EGLint flags) const {
        expect(eglClientWaitSync(d, f, flags, deadline_ns) == EGL_CONDITION_SATISFIED,
               EGL_SUCCESS, "bounded client wait");
        require(attr(f, EGL_SYNC_STATUS) == EGL_SIGNALED, "signaled status");
        expect(eglClientWaitSync(d, f, 0, 0) == EGL_CONDITION_SATISFIED,
               EGL_SUCCESS, "stable zero-time poll");
        ++completions;
    }

    void retire(EGLSync f) const {
        expect(eglDestroySync(d, f), EGL_SUCCESS, "destroy fence");
        // No intervening allocation can recycle the retired handle.
        EGLAttrib v = 71;
        expect(!eglGetSyncAttrib(d, f, EGL_SYNC_STATUS, &v) && v == 71,
               EGL_BAD_PARAMETER, "query destroyed fence");
        expect(eglClientWaitSync(d, f, 0, 0) == EGL_FALSE,
               EGL_BAD_PARAMETER, "client wait destroyed fence");
        expect(!eglWaitSync(d, f, 0), EGL_BAD_PARAMETER, "server wait destroyed fence");
        expect(!eglDestroySync(d, f), EGL_BAD_PARAMETER, "duplicate destroy");
    }

    void run(bool reverse, const GL &producer, const GL &consumer) const {
        expect(eglCreateSync(d, EGL_SYNC_FENCE, nullptr) == EGL_NO_SYNC,
               EGL_BAD_MATCH, "create without context");
        bind(reverse);
        const EGLAttrib invalid[]{EGL_SYNC_STATUS, EGL_SIGNALED, EGL_NONE};
        expect(eglCreateSync(d, EGL_SYNC_FENCE, invalid) == EGL_NO_SYNC,
               EGL_BAD_ATTRIBUTE, "invalid creation attribute");
        expect(eglCreateSync(d, EGL_NONE, nullptr) == EGL_NO_SYNC,
               EGL_BAD_PARAMETER, "invalid sync type");
        producer.paint(reverse, false);
        EGLSync first = create(reverse);
        producer.flush();
        require(producer.error() == GL_NO_ERROR, "producer flush");
        unbind();
        expect(!eglWaitSync(d, first, 0), EGL_BAD_MATCH, "server wait without context");
        bind(!reverse);
        expect(!eglWaitSync(d, first, EGL_SYNC_FLUSH_COMMANDS_BIT),
               EGL_BAD_PARAMETER, "client flag passed to server");
        EGLAttrib v = 95;
        expect(!eglGetSyncAttrib(d, first, EGL_NONE, &v) && v == 95,
               EGL_BAD_ATTRIBUTE, "invalid query key");
        server(first);
        // No draw or client wait between the incoming server wait and its relay.
        EGLSync relay = create(!reverse);
        retire(first);
        consumer.paint(reverse, true);
        EGLSync finished = create(reverse);
        consumer.flush();
        require(consumer.error() == GL_NO_ERROR, "consumer flush");
        unbind();

        bind(reverse);
        server(relay);
        server(finished);
        // Read before any successful CPU-side fence wait can hide ordering problems.
        producer.verify(reverse);
        complete(relay, EGL_SYNC_FLUSH_COMMANDS_BIT);
        retire(relay);
        unbind();
        complete(finished, 0); // Client waits need no current context.
        bind(!reverse);
        consumer.verify(reverse);
        retire(finished);
        unbind();
        std::printf("direction=%s fences=3 server_waits=3 client_waits=2 reads=2 pixels=%d rejects=18\n",
                    reverse ? "ES-GL" : "GL-ES", 2 * width * height);
    }
};

EGLContext context(EGLDisplay d, EGLConfig cfg, bool mobile) {
    expect(eglBindAPI(mobile ? EGL_OPENGL_ES_API : EGL_OPENGL_API), EGL_SUCCESS, "bind for create");
    const EGLint desktop[]{EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3,
                           EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                           EGL_NONE};
    const EGLint es[]{EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
    auto c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, mobile ? es : desktop);
    expect(c != EGL_NO_CONTEXT, EGL_SUCCESS, "create context");
    return c;
}
} // namespace

int main(int argc, char **argv) try {
    require(argc == 2 && !std::strcmp(argv[1], "software"), "usage: fence software");
    auto d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    expect(d != EGL_NO_DISPLAY, EGL_SUCCESS, "surfaceless display");
    EGLint major{}, minor{};
    expect(eglInitialize(d, &major, &minor), EGL_SUCCESS, "initialize");
    require(major == 1 && minor >= 5, "EGL 1.5 required");
    const EGLint cfg[]{EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                       EGL_OPENGL_BIT | EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                       EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_SAMPLE_BUFFERS, 0, EGL_NONE};
    EGLConfig config{};
    EGLint count{};
    expect(eglChooseConfig(d, cfg, &config, 1, &count) && count == 1, EGL_SUCCESS, "config");
    const EGLint dimensions[]{EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
    auto p = eglCreatePbufferSurface(d, config, dimensions);
    expect(p != EGL_NO_SURFACE, EGL_SUCCESS, "pbuffer");
    Session s{d, p, context(d, config, false), context(d, config, true)};
    s.bind(false);
    const GL desktop;
    desktop.identify(false);
    s.unbind();
    s.bind(true);
    const GL mobile;
    mobile.identify(true);
    s.unbind();

    s.run(false, desktop, mobile);
    s.run(true, mobile, desktop);
    expect(eglDestroyContext(d, s.gl), EGL_SUCCESS, "destroy GL");
    expect(eglDestroyContext(d, s.es), EGL_SUCCESS, "destroy ES");
    expect(eglDestroySurface(d, p), EGL_SUCCESS, "destroy surface");
    expect(eglTerminate(d), EGL_SUCCESS, "terminate");
    expect(eglReleaseThread(), EGL_SUCCESS, "release thread");
    require(fences == 6 && waits == 6 && completions == 4 && reads == 4 && rejected == 36,
            "totals");
    std::printf("EGL_CORE_SYNC_PASS fences=%u server_waits=%u client_waits=%u reads=%u pixels=%u rejects=%u\n",
                fences, waits, completions, reads, reads * width * height, rejected);
    require(!std::fflush(stdout) && !std::ferror(stdout), "stdout");
    return 0;
} catch (const std::exception &e) {
    std::fprintf(stderr, "EGL_CORE_SYNC_FAIL %s\n", e.what());
    return 1;
}
