// Short offscreen clock probe. Runs as deck. Link to the target's glibc and GLVND.
// No surface on the desktop and no persistent shader cache.
extern "C" {
using E = void *;
using U = unsigned;
using I = int;
E eglGetPlatformDisplay(U, E, const long *);
U eglInitialize(E,I*,I*);
U eglChooseConfig(E,const I*,E*,I,I*);
E eglCreatePbufferSurface(E,E,const I*);
E eglCreateContext(E,E,E,const I*);
U eglMakeCurrent(E,E,E,E);
U eglTerminate(E);
const char* glGetString(U);
U glCreateShader(U);
void glShaderSource(U,I,const char *const*,const I*);
void glCompileShader(U);
U glCreateProgram();
void glAttachShader(U,U);
void glLinkProgram(U);
void glUseProgram(U);
void glGetProgramiv(U,U,I*);
void glDrawArrays(U,I,I);
void glReadPixels(I,I,I,I,U,U,void*);
void glFinish();
void glUniform1f(I,float);
I glGetUniformLocation(U,const char*);
U glGetError();
int printf(const char*,...);
char *strstr(const char*,const char*);
int getuid();
struct Time { long sec, ns; };
int clock_gettime(int,Time*);
int usleep(unsigned);
#ifdef POWER_TEST
int pthread_create(unsigned long*,const void*,void*(*)(void*),void*);
int pthread_join(unsigned long,void**);
#endif
}
static long now() {
    Time t{};
    return clock_gettime(1,&t)==0 ? 1000000L*t.sec+t.ns/1000 : -1;
}
#ifdef POWER_TEST
static int done=0;
static unsigned long blocks=0;
static unsigned long checksum=1;
static void* cpu_worker(void*) {
    while(!__atomic_load_n(&done,__ATOMIC_RELAXED)){
        for(int i=0;i<16000;i++) checksum=checksum*6364136223846793005UL+1;
        ++blocks;
    }
    return nullptr;
}
#endif
int main(int argc, char** argv) {
    if (getuid()!=1000 || argc!=2) return 1;
    if (argv[1][0]=='c') {
        unsigned long x=1;
        long start=now();
        do {
            for(int i=0;i<16000;i++) x=(x*6364136223846793005UL)+1;
        } while (now()-start < 360000);
        printf("CPU pulse %ld us checksum=%lx\n",now()-start,x);
        return 0;
    }
    E d=eglGetPlatformDisplay(0x31DD,nullptr,nullptr); // EGL_PLATFORM_SURFACELESS_MESA
    E cfg=nullptr;
    I n=0;
    const I attrs[]={0x3033,1,0x3040,0x40,0x3024,8,0x3023,8,0x3022,8,0x3038};
    if(!d || !eglInitialize(d,nullptr,nullptr) || !eglChooseConfig(d,attrs,&cfg,1,&n) || n!=1) return 2;
    const I pa[]={0x3057,1024,0x3056,640,0x3038}, ca[]={0x3098,3,0x3038};
    E surface=eglCreatePbufferSurface(d,cfg,pa);
    E c=eglCreateContext(d,cfg,nullptr,ca);
    if(!surface || !c || !eglMakeCurrent(d,surface,surface,c)) return 3;
    const char* renderer=glGetString(0x1F01);
    const char* version=glGetString(0x1F02);
    if(!renderer || !version || !strstr(renderer,"5100") || !strstr(version,"27.0.0-devel")) return 4;
    printf("GPU %s %s\n",renderer,version);
    const U p=glCreateProgram();
    auto shader=[&](U type,const char *s){
        const U id=glCreateShader(type);
        glShaderSource(id,1,&s,nullptr);
        glCompileShader(id);
        glAttachShader(p,id);
    };
    shader(0x8B31,"#version 300 es\nvoid main(){gl_Position=vec4(gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.,0.,1.);}");
    shader(0x8B30,"#version 300 es\nprecision highp float; uniform float u; out vec4 color; void main(){color=vec4(u,gl_FragCoord.x/1024.,0.,1.);}");
    glLinkProgram(p);
    I linked=0;
    glGetProgramiv(p,0x8B82,&linked);
    if(!linked) return 5;
    glUseProgram(p);
    I loc=glGetUniformLocation(p,"u");
    if(loc<0) return 6;
#ifdef POWER_TEST
    unsigned long thread;
    if(pthread_create(&thread,nullptr,cpu_worker,nullptr)) return 9;
    const long duration=argv[1][0]=='l' ? 30000000 : 4000000;
#else
    const long duration=250000;
#endif
    long start=now();
    unsigned draws=0;
    do {
        glUniform1f(loc,float(draws%2));
        glDrawArrays(4,0,3);
        ++draws;
        // Leave work queued between draws so the GPU does not idle on
        // a CPU round trip after every triangle. Bound the queue to 8.
        if (draws % 8 == 0) glFinish();
        if(glGetError()) return 7;
    } while (now()-start < duration);
    glFinish();
#ifdef POWER_TEST
    __atomic_store_n(&done,1,__ATOMIC_RELAXED);
    if(pthread_join(thread,nullptr) || !blocks) return 10;
    printf("MIXED CPU blocks=%lu checksum=%lx\n",blocks,checksum);
#endif
    unsigned char pixel[4]={};
    glReadPixels(512,320,1,1,0x1908,0x1401,pixel);
    printf("GPU pulse %ld us draws=%u RGBA=%u,%u,%u,%u\n",now()-start,draws,pixel[0],pixel[1],pixel[2],pixel[3]);
    if(glGetError() || pixel[0]!=255*((draws-1)%2) || pixel[1]<127 || pixel[1]>129 || pixel[2]!=0 || pixel[3]!=255) return 8;
    eglMakeCurrent(d,nullptr,nullptr,nullptr);
    eglTerminate(d);
    return 0;
}
