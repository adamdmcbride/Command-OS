// SPDX-License-Identifier: MIT
// Isolated nested X11 diagnostic. The parent verifies providers and health.
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <array>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr int W = 1920, H = 1080;
constexpr int xedge[] = {0, 17, 511, 1025, 1903, W};
constexpr int yedge[] = {0, 63, 513, 1071, H};
constexpr size_t pixels = W * H;
constexpr size_t guard = 64;
using Bytes = std::vector<unsigned char>;

// Lower-left origin. The first two channels uniquely identify the tile.
std::array<unsigned char, 4> rgba(int frame, int i, int j) {
    return {static_cast<unsigned char>(7 + i * 47 + frame * 17),
            static_cast<unsigned char>(11 + j * 51 + frame * 29),
            static_cast<unsigned char>(229 - i * 27 - j * 11 - frame * 19),
            static_cast<unsigned char>(47 + frame * 67)};
}

template<class Read>
bool check(int frame, Read read, bool alpha) {
    for (int y = 0, j = 0; y < H; ++y) {
        j += y == yedge[j + 1];
        for (int x = 0, i = 0; x < W; ++x) {
            i += x == xedge[i + 1];
            auto c = rgba(frame, i, j);
            const unsigned expected = (unsigned(c[3]) << 24) | (c[0] << 16) | (c[1] << 8) | c[2];
            if ((expected ^ read(x,y)) & (alpha ? 0xffffffffu : 0xffffffu))
                return false;
        }
    }
    return true;
}

bool framebuffer(int frame, const Bytes &buf) {
    if (buf.size() != 4 * pixels + 2 * guard) return false;
    for (size_t k = 0; k < guard; ++k)
        if (buf[k] != 0xa5 || buf[buf.size()-1-k] != 0xa5) return false;
    return check(frame, [&](int x, int y) {
        auto p = &buf[guard + (y * W + x) * 4];
        return (unsigned(p[3]) << 24) | (p[0] << 16) | (p[1] << 8) | p[2];
    }, true);
}

bool visible(int frame, XImage *im) {
    if (!im || im->width != W || im->height != H || im->depth != 24 ||
        im->bits_per_pixel != 32 || im->red_mask != 0xff0000 ||
        im->green_mask != 0xff00 || im->blue_mask != 0xff) return false;
    return check(frame, [&](int x, int y) {
        return unsigned(XGetPixel(im,x,H-1-y));
    }, false);
}

bool selftest() {
    for (int frame = 0; frame < 3; ++frame) {
        Bytes buf(4 * pixels + 2 * guard, 0xa5);
        std::vector<uint32_t> rgb(pixels);
        XImage im{};
        im.width=W; im.height=H; im.format=ZPixmap;
        im.byte_order=LSBFirst; im.bitmap_unit=32; im.bitmap_pad=32;
        im.depth=24; im.bits_per_pixel=32; im.bytes_per_line=W*4;
        im.red_mask=0xff0000; im.green_mask=0xff00; im.blue_mask=0xff;
        im.data = reinterpret_cast<char *>(rgb.data());
        if (!XInitImage(&im)) return false;
        for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 5; ++i) {
            const auto c = rgba(frame,i,j);
            for (int y=yedge[j]; y<yedge[j+1]; ++y)
            for (int x=xedge[i]; x<xedge[i+1]; ++x) {
                std::memcpy(&buf[guard+4*(y*W+x)],c.data(),4);
                rgb[(H-1-y)*W+x] = (c[0]<<16)|(c[1]<<8)|c[2];
            }
        }
        if (!framebuffer(frame,buf) || !visible(frame,&im) ||
            visible((frame+1)%3,&im)) return false;
        for (size_t offset : {size_t(0), guard+3, guard+4*pixels-4, buf.size()-1}) {
            buf[offset] ^= 1;
            if (framebuffer(frame,buf)) return false;
            buf[offset] ^= 1;
        }
        rgb[0] ^= 1;
        if (visible(frame,&im)) return false;
        rgb[0] ^= 1;
        im.red_mask=0;
        if (visible(frame,&im)) return false;
    }
    return true;
}
}

int main(int argc, char **argv) {
    if (argc==2 && !std::strcmp(argv[1],"--selftest")) {
        if (!selftest()) return 1;
        std::puts("SELFTEST frames=3 rejects=21");
        return 0;
    }
    if (argc != 2 || std::strcmp(argv[1],"--nested")) return 2;
#define REQUIRE(expr) do { if (!(expr)) { std::fprintf(stderr,"STOP %d %s\n",__LINE__,#expr); return 3; } } while (false)
    const char *display = std::getenv("DISPLAY");
    REQUIRE(display && display[0]==':' && display[1]>='1' && display[1]<='9' &&
            std::strspn(display+1,"0123456789") == std::strlen(display+1));
    auto d = XOpenDisplay(display);
    REQUIRE(d && ScreenCount(d)==1 && DefaultDepth(d,0)==24);
    auto egl = eglGetDisplay(d);
    REQUIRE(egl!=EGL_NO_DISPLAY && eglInitialize(egl,nullptr,nullptr));
    REQUIRE(eglBindAPI(EGL_OPENGL_ES_API));
    const EGLint attributes[] = {EGL_SURFACE_TYPE,EGL_WINDOW_BIT,EGL_RENDERABLE_TYPE,
        EGL_OPENGL_ES2_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,
        EGL_ALPHA_SIZE,8,EGL_DEPTH_SIZE,32,EGL_STENCIL_SIZE,0,EGL_NONE};
    EGLConfig cfg{};
    EGLint count=0, visual=0;
    REQUIRE(eglChooseConfig(egl,attributes,&cfg,1,&count) && count==1);
    REQUIRE(eglGetConfigAttrib(egl,cfg,EGL_NATIVE_VISUAL_ID,&visual));
    XVisualInfo target{};
    target.visualid = visual;
    int n=0;
    auto vi = XGetVisualInfo(d,VisualIDMask,&target,&n);
    REQUIRE(vi && n==1 && vi->depth==24 && vi->screen==0);
    auto root = RootWindow(d,0);
    XSetWindowAttributes attr{};
    attr.colormap = XCreateColormap(d,root,vi->visual,AllocNone);
    auto w = XCreateWindow(d,root,0,0,W,H,0,24,InputOutput,vi->visual,CWColormap|CWBorderPixel,&attr);
    REQUIRE(w);
    XFree(vi);
    XStoreName(d,w,"Command DRI3 RGB check");
    XMapWindow(d,w);
    XSync(d,False);
    auto surf=eglCreateWindowSurface(egl,cfg,w,nullptr);
    const EGLint attrs[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};
    auto ctx=eglCreateContext(egl,cfg,EGL_NO_CONTEXT,attrs);
    REQUIRE(surf!=EGL_NO_SURFACE && ctx!=EGL_NO_CONTEXT && eglMakeCurrent(egl,surf,surf,ctx));
    REQUIRE(eglSwapInterval(egl,0));
    auto renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    REQUIRE(renderer && !std::strcmp(renderer,"V3D 7.1.10.2"));
    for (auto p : {GL_RED_BITS,GL_GREEN_BITS,GL_BLUE_BITS,GL_ALPHA_BITS,GL_SAMPLES}) {
        GLint v=-1;
        glGetIntegerv(p,&v);
        REQUIRE(v==(p==GL_SAMPLES ? 0 : 8));
    }
    std::puts("READY");
    std::fflush(stdout);
    pollfd fd{STDIN_FILENO,POLLIN,0};
    char c=0;
    REQUIRE(poll(&fd,1,8000)==1 && (fd.revents&POLLIN) && read(STDIN_FILENO,&c,1)==1 && c=='G');
    auto shader = [](GLenum type, const char *text) {
        GLuint s=glCreateShader(type);
        glShaderSource(s,1,&text,nullptr);
        glCompileShader(s);
        GLint ok=0;
        glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
        return ok ? s : 0u;
    };
    auto vs=shader(GL_VERTEX_SHADER,
                   "attribute vec2 p; void main(){ gl_Position=vec4(p,0.0,1.0); }");
    auto fs=shader(GL_FRAGMENT_SHADER,
                   "precision highp float; uniform vec4 c; void main(){ gl_FragColor=c; }");
    REQUIRE(vs && fs);
    GLuint program=glCreateProgram();
    glAttachShader(program,vs);
    glAttachShader(program,fs);
    glBindAttribLocation(program,0,"p");
    glLinkProgram(program);
    GLint linked=0;
    glGetProgramiv(program,GL_LINK_STATUS,&linked);
    REQUIRE(linked);
    glUseProgram(program);
    GLint uniform=glGetUniformLocation(program,"c");
    REQUIRE(uniform>=0);
    const GLfloat tri[]={-1,-1,3,-1,-1,3};
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,tri);
    glEnableVertexAttribArray(0);
    glViewport(0,0,W,H);
    glDisable(GL_DITHER);
    glEnable(GL_SCISSOR_TEST);
    for (int frame=0;frame<3;++frame) {
        XWindowAttributes current{};
        REQUIRE(XGetWindowAttributes(d,w,&current) && current.map_state==IsViewable &&
                current.width==W && current.height==H && current.depth==24);
        for (int j=0;j<4;++j)
        for (int i=0;i<5;++i) {
            const auto color=rgba(frame,i,j);
            glScissor(xedge[i],yedge[j],xedge[i+1]-xedge[i],yedge[j+1]-yedge[j]);
            glUniform4f(uniform,color[0]/255.f,color[1]/255.f,color[2]/255.f,color[3]/255.f);
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        Bytes buf(4*pixels+2*guard,0xa5);
        glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,buf.data()+guard);
        REQUIRE(glGetError()==GL_NO_ERROR && framebuffer(frame,buf));
        REQUIRE(eglSwapBuffers(egl,surf));
        bool match=false;
        for (int attempt=0;attempt<4 && !match;attempt++) {
            usleep(50000);
            XImage *im=XGetImage(d,w,0,0,W,H,AllPlanes,ZPixmap);
            REQUIRE(im);
            match=visible(frame,im);
            XDestroyImage(im);
        }
        REQUIRE(match);
        std::printf("FRAME %d rgba=%zu rgb=%zu\n",frame,pixels,pixels);
    }
    glUseProgram(0);
    glDeleteProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    REQUIRE(glGetError()==GL_NO_ERROR);
    REQUIRE(eglMakeCurrent(egl,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    REQUIRE(eglDestroyContext(egl,ctx) && eglDestroySurface(egl,surf) && eglTerminate(egl));
    XDestroyWindow(d,w);
    XFreeColormap(d,attr.colormap);
    XCloseDisplay(d);
    std::puts("PIXELS_OK");
}
