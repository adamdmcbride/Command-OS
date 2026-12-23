// SPDX-License-Identifier: MIT
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "REFUSED %d %s\n", __LINE__, #expr); std::exit(2); } } while (0)

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>
template<class T> static T load(const char *name) {
    auto fn = wglGetProcAddress(name);
    CHECK(fn && uintptr_t(fn) > 3 && uintptr_t(fn) != UINTPTR_MAX);
    return reinterpret_cast<T>(fn);
}
#define METHODS(X) \
    X(CreateShader,CREATESHADER) X(ShaderSource,SHADERSOURCE) X(CompileShader,COMPILESHADER) \
    X(GetShaderiv,GETSHADERIV) X(GetShaderInfoLog,GETSHADERINFOLOG) X(AttachShader,ATTACHSHADER) \
    X(DeleteShader,DELETESHADER) X(CreateProgram,CREATEPROGRAM) X(LinkProgram,LINKPROGRAM) \
    X(GetProgramiv,GETPROGRAMIV) X(GetProgramInfoLog,GETPROGRAMINFOLOG) X(UseProgram,USEPROGRAM) \
    X(DeleteProgram,DELETEPROGRAM) X(GetUniformLocation,GETUNIFORMLOCATION) X(Uniform1i,UNIFORM1I) \
    X(GenVertexArrays,GENVERTEXARRAYS) X(BindVertexArray,BINDVERTEXARRAY) \
    X(GenBuffers,GENBUFFERS) X(BindBuffer,BINDBUFFER) X(BufferData,BUFFERDATA) \
    X(BindBufferBase,BINDBUFFERBASE) X(TexStorage2D,TEXSTORAGE2D) X(GenFramebuffers,GENFRAMEBUFFERS) \
    X(BindFramebuffer,BINDFRAMEBUFFER) X(FramebufferTexture2D,FRAMEBUFFERTEXTURE2D) \
    X(CheckFramebufferStatus,CHECKFRAMEBUFFERSTATUS) X(PatchParameteri,PATCHPARAMETERI) \
    X(ClearBufferuiv,CLEARBUFFERUIV)
#define DECLARE(N,U) static PFNGL##U##PROC gl##N;
METHODS(DECLARE)
struct Context {
    HWND window;
    HDC dc;
    HGLRC rc;
    explicit Context(bool es) {
        window = CreateWindowA("STATIC","",WS_POPUP,0,0,32,32,nullptr,nullptr,nullptr,nullptr);
        CHECK(window);
        dc = GetDC(window);
        PIXELFORMATDESCRIPTOR p{};
        p.nSize = sizeof(p);
        p.nVersion = 1;
        p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        p.iPixelType = PFD_TYPE_RGBA;
        p.cColorBits = 32;
        int fmt = ChoosePixelFormat(dc,&p);
        CHECK(fmt && SetPixelFormat(dc,fmt,&p));
        auto first = wglCreateContext(dc);
        CHECK(first && wglMakeCurrent(dc,first));
        auto create = load<PFNWGLCREATECONTEXTATTRIBSARBPROC>("wglCreateContextAttribsARB");
        const int opts[] = {WGL_CONTEXT_MAJOR_VERSION_ARB,es?3:4,WGL_CONTEXT_MINOR_VERSION_ARB,
            es?2:6,WGL_CONTEXT_PROFILE_MASK_ARB,es?WGL_CONTEXT_ES2_PROFILE_BIT_EXT:WGL_CONTEXT_CORE_PROFILE_BIT_ARB,0};
        rc = create(dc,nullptr,opts);
        CHECK(rc && wglMakeCurrent(dc,rc) && wglDeleteContext(first));
#define RESOLVE(N,U) gl##N = load<PFNGL##U##PROC>("gl" #N);
        METHODS(RESOLVE)
        // No fallback to Microsoft GDI or a software renderer.
        auto renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        CHECK(renderer && (std::strstr(renderer,"GeForce GTX 1070 Ti") ||
              std::strstr(renderer,"Arc(TM) B580") || std::strstr(renderer,"AMD Radeon(TM) Graphics")));
    }
    ~Context() {
        CHECK(wglMakeCurrent(nullptr,nullptr) && wglDeleteContext(rc));
        CHECK(ReleaseDC(window,dc) && DestroyWindow(window));
    }
};
#else
#define GL_GLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>
#include <unistd.h>
#include <cerrno>
struct Context {
    EGLDisplay d;
    EGLContext ctx;
    explicit Context(bool es) {
        alarm(30);
        CHECK(access("/dev/dri",F_OK) != 0 && errno==ENOENT && !std::getenv("LD_PRELOAD"));
        d=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
        CHECK(d && eglInitialize(d,nullptr,nullptr));
        CHECK(eglBindAPI(es?EGL_OPENGL_ES_API:EGL_OPENGL_API));
        EGLint opts[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,
                       es?EGL_OPENGL_ES3_BIT:EGL_OPENGL_BIT,EGL_NONE};
        EGLConfig cfg;
        EGLint n=0;
        CHECK(eglChooseConfig(d,opts,&cfg,1,&n) && n==1);
        EGLint attrs[]={EGL_CONTEXT_MAJOR_VERSION,es?3:4,EGL_CONTEXT_MINOR_VERSION,es?2:6,
                        es?EGL_NONE:EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
        ctx=eglCreateContext(d,cfg,nullptr,attrs);
        CHECK(ctx && eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,ctx));
        auto renderer=reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        CHECK(renderer && std::string(renderer)=="zink Vulkan 1.4(llvmpipe (LLVM 19.1.7, 128 bits) (MESA_LLVMPIPE))");
    }
    ~Context() {
        CHECK(eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
        CHECK(eglDestroyContext(d,ctx) && eglTerminate(d));
    }
};
#endif
