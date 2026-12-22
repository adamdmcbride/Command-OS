// Unprivileged client of a *private* 640x360 Xwayland display. The operator
// must independently check Gamescope, Xwayland, the provider and the seat.
#include <GL/glx.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <unistd.h>

static bool private_display(const char* name) {
    return name && name[0]==':' && name[1]>='1' && name[1]<='9' &&
        !name[1+std::strspn(name+1,"0123456789")];
}
static int errors;
static int record_error(Display*,XErrorEvent*) {
    ++errors;
    return 0;
}
int main() {
    setvbuf(stdout,nullptr,_IOLBF,0);
    const auto display=std::getenv("DISPLAY");
    if(!getuid() || getuid()!=geteuid() || !private_display(display)) return 77;
    for(auto var:{"MESA_GL_VERSION_OVERRIDE","MESA_GLSL_VERSION_OVERRIDE","MESA_EXTENSION_OVERRIDE",
                  "LIBGL_ALWAYS_SOFTWARE","GALLIUM_DRIVER","LD_PRELOAD","MESA_LOADER_DRIVER_OVERRIDE"})
        if(std::getenv(var)) return 64;
    auto d=XOpenDisplay(display);
    if(!d) return 10;
    XSetErrorHandler(record_error);
    const int screen=DefaultScreen(d);
    constexpr int width=640,height=360;
    if(DisplayWidth(d,screen)!=width || DisplayHeight(d,screen)!=height) return 11;
    int attrs[]={GLX_RGBA,GLX_DOUBLEBUFFER,GLX_RED_SIZE,8,GLX_GREEN_SIZE,8,GLX_BLUE_SIZE,8,None};
    auto vis=glXChooseVisual(d,screen,attrs);
    if(!vis) return 12;
    auto ctx=glXCreateContext(d,vis,nullptr,True);
    if(!ctx) return 13;
    auto root=RootWindow(d,screen);
    XSetWindowAttributes a{};
    a.colormap=XCreateColormap(d,root,vis->visual,AllocNone);
    auto w=XCreateWindow(d,root,0,0,width,height,0,vis->depth,InputOutput,vis->visual,CWColormap,&a);
    XStoreName(d,w,"Command Gamescope readback");
    XMapRaised(d,w);
    XSync(d,False);
    if(errors || !glXMakeCurrent(d,w,ctx)) return 14;
    const auto renderer=reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    if(!renderer || !glXIsDirect(d,ctx)) return 15;
    const bool v3d=!std::strcmp(renderer,"V3D 7.1.10.2");
    std::printf("READBACK display=%s window=0x%lx direct=1 renderer=%s\n",display,w,renderer);
    glReadBuffer(GL_BACK);
    glEnable(GL_SCISSOR_TEST);
    unsigned matches=0,visible=0;
    for(int frame=0;frame<120;++frame) {
        // Blue and green panels trade sides halfway through. Read the
        // back buffer before each swap, never another client's window.
        for(int side=0;side<2;++side) {
            const int green=side^(frame>=60);
            glScissor(side*width/2,0,width/2,height);
            glClearColor(0,green,1-green,1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        if(frame%10==0) {
            XWindowAttributes attr{};
            if(XGetWindowAttributes(d,w,&attr) && attr.map_state==IsViewable &&
               attr.width==width && attr.height==height) ++visible;
            for(int side=0;side<2;++side) {
                unsigned char pixels[16][4]{};
                glReadPixels(width/4+side*width/2-2,height/2-2,4,4,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
                const int green=(frame<60 ? side : 1-side)*255;
                for(auto& px:pixels) matches+=px[0]==0 && px[1]==green && px[2]==255-green;
            }
        }
        glXSwapBuffers(d,w);
        usleep(30000);
    }
    glFinish();
    auto error=glGetError();
    glXMakeCurrent(d,None,nullptr);
    glXDestroyContext(d,ctx);
    XDestroyWindow(d,w);
    XFreeColormap(d,a.colormap);
    XFree(vis);
    XCloseDisplay(d);
    std::printf("READBACK swaps=120 pixels=%u/384 viewable=%u/12 gl_errors=%u x_errors=%d v3d=%d\n",
                matches,visible,error,errors,v3d);
    if(matches!=384 || visible!=12 || error || errors) return 20;
    return v3d?0:16;
}
