// SPDX-License-Identifier: MIT
#define TRANSPORT_CONTROL
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include "sweep.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <cassert>
int main() {
    auto d=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
    assert(d && eglInitialize(d,nullptr,nullptr));
    EGLConfig cfg;int n=0;
    EGLint a[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    assert(eglChooseConfig(d,a,&cfg,1,&n)&&n==1);
    EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE},sa[]={EGL_WIDTH,64,EGL_HEIGHT,64,EGL_NONE};
    auto c=eglCreateContext(d,cfg,nullptr,ca);
    auto surf=eglCreatePbufferSurface(d,cfg,sa);
    assert(c && surf && eglMakeCurrent(d,surf,surf,c));
    auto renderer=(const char*)glGetString(GL_RENDERER);
    assert(renderer && !std::strncmp(renderer,"llvmpipe (",10));
    assert(sweep::selftest() && sweep::run());
    assert(eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    assert(eglDestroyContext(d,c) && eglDestroySurface(d,surf) && eglTerminate(d));
}
