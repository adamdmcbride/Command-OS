// SPDX-License-Identifier: MIT
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>

static void check(bool ok, const char *where) {
    if (!ok)
        throw std::runtime_error(where);
}
static void extensions(std::set<std::string> &names, const char *raw) {
    check(raw && raw[0], "EGL extension string");
    std::istringstream tokens(raw);
    for (std::string t; tokens >> t;) {
        check(t.find("EGL_") == 0, "EGL name");
        names.insert(t);
    }
}
int main(int argc, char **argv) try {
    check(argc == 2 && (!std::strcmp(argv[1], "gles2") || !std::strcmp(argv[1], "gl")), "argument");
    const bool es = !std::strcmp(argv[1], "gles2");
    std::set<std::string> client, display, names;
    extensions(client, eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS));
    auto d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    EGLint a{}, b{};
    check(d != EGL_NO_DISPLAY && eglInitialize(d, &a, &b) && a == 1 && b >= 5, "EGL 1.5");
    extensions(display, eglQueryString(d, EGL_EXTENSIONS));
    check(eglBindAPI(es ? EGL_OPENGL_ES_API : EGL_OPENGL_API), "bind");
    const EGLint cfg[]{EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                       es ? EGL_OPENGL_ES3_BIT : EGL_OPENGL_BIT, EGL_NONE};
    EGLConfig config{};
    EGLint n{};
    check(eglChooseConfig(d, cfg, &config, 1, &n) && n == 1, "config");
    const EGLint desktop[]{EGL_CONTEXT_MAJOR_VERSION,
                           4,
                           EGL_CONTEXT_MINOR_VERSION,
                           6,
                           EGL_CONTEXT_OPENGL_PROFILE_MASK,
                           EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                           EGL_NONE};
    const EGLint mobile[]{EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    auto c = eglCreateContext(d, config, EGL_NO_CONTEXT, es ? mobile : desktop);
    check(c != EGL_NO_CONTEXT && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c), "context");
    auto string = reinterpret_cast<PFNGLGETSTRINGPROC>(eglGetProcAddress("glGetString"));
    auto indexed = reinterpret_cast<PFNGLGETSTRINGIPROC>(eglGetProcAddress("glGetStringi"));
    auto integer = reinterpret_cast<PFNGLGETINTEGERVPROC>(eglGetProcAddress("glGetIntegerv"));
    auto error = reinterpret_cast<PFNGLGETERRORPROC>(eglGetProcAddress("glGetError"));
    check(string && indexed && integer && error, "GL entry points");
    auto renderer = reinterpret_cast<const char *>(string(GL_RENDERER));
    auto version = reinterpret_cast<const char *>(string(GL_VERSION));
    auto language = reinterpret_cast<const char *>(string(GL_SHADING_LANGUAGE_VERSION));
    check(renderer && version && language && !std::strcmp(renderer, "V3D 7.1.10.2"),
          "V3D renderer");
    GLint major{}, minor{}, count{}, mask{};
    integer(GL_MAJOR_VERSION, &major);
    integer(GL_MINOR_VERSION, &minor);
    if (!es)
        integer(0x9126 /* GL_CONTEXT_PROFILE_MASK */, &mask);
    check(es ? major == 3 && minor == 2 : major == 4 && minor == 6 && (mask & 1),
          "GL version/profile");
    std::fprintf(stderr, "EGL %d.%d %s %s %s\n", a, b, renderer, version, language);
    integer(GL_NUM_EXTENSIONS, &count);
    check(count > 0 && count < 65536 && error() == GL_NO_ERROR, "count");
    for (GLint i = 0; i < count; ++i) {
        auto t = reinterpret_cast<const char *>(indexed(GL_EXTENSIONS, i));
        check(t && !std::strncmp(t, "GL_", 3) && !std::strpbrk(t, "\t\r\n ") &&
                  names.insert(t).second,
              "GL name");
    }
    check(error() == GL_NO_ERROR &&
              eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT) &&
              eglDestroyContext(d, c) && eglTerminate(d) && eglReleaseThread(),
          "release");
    for (auto &name : client)
        std::printf("egl\tclient\t%s\t1\n", name.c_str());
    for (auto &name : display)
        std::printf("egl\tdisplay\t%s\t1\n", name.c_str());
    for (auto &name : names)
        std::printf("%s\textension\t%s\t1\n", argv[1], name.c_str());
    std::printf("%s\tend\t%s\t%zu\n", argv[1], argv[1],
                client.size() + display.size() + names.size());
    check(!std::fflush(stdout) && !std::ferror(stdout), "write");
    return 0;
} catch (const std::exception &e) {
    std::fprintf(stderr, "GL discovery stopped at %s\n", e.what());
    return 1;
}
