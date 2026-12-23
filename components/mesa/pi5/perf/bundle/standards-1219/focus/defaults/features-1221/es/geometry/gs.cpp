// SPDX-License-Identifier: MIT
// Image-writing GS after transform feedback. Shim modes record only.
// Software modes check the image and guard texels after every draw.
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
static GLuint geometry(bool desktop) {
    const GLuint p = glCreateProgram();
    const std::string header = desktop ? "#version 430 core\n" :
        "#version 320 es\nprecision highp float; precision highp int;\n";
    auto add = [&](GLenum type, const char *body) {
        auto source = header + body;
        auto text = source.c_str();
        auto shader = glCreateShader(type);
        glShaderSource(shader,1,&text,nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        char log[1024]{};
        if (!ok) glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
        require(ok,log);
        glAttachShader(p,shader);
        glDeleteShader(shader);
    };
    // The extra vertex input gives the unmodified desktop software driver
    // the same stride as the capture. It is independent of the SO buffer.
    add(GL_VERTEX_SHADER,R"(
        layout(location=0) in uint bias;
        flat out uvec2 ids;
        void main() {
            ids=uvec2(uint(gl_VertexID)+bias,uint(gl_InstanceID));
            gl_Position=vec4(0.,0.,0.,1.);
        })");
    add(GL_GEOMETRY_SHADER,R"(
        layout(points) in;
        layout(points,max_vertices=1) out;
        flat in uvec2 ids[];
        layout(binding=0,r32ui) uniform writeonly highp uimage2D img;
        void main() {
            uvec2 v=ids[0];
            uint value=0xabc00000u+256u*v.y+v.x;
            imageStore(img,ivec2(v),uvec4(value,0u,0u,0u));
            gl_Position=vec4(0.,0.,0.,1.);
            EmitVertex();
            EndPrimitive();
        })");
    add(GL_FRAGMENT_SHADER,"out vec4 color; void main(){color=vec4(1.);}");
    glLinkProgram(p);
    GLint linked=0;
    glGetProgramiv(p,GL_LINK_STATUS,&linked);
    char reason[1024]{};
    if (!linked) glGetProgramInfoLog(p,sizeof(reason),nullptr,reason);
    require(linked,reason);
    return p;
}
static constexpr GLuint sentinel=0x77777777u;
using Data=std::array<GLuint,32>;
int main(int argc, char **argv) {
    require(argc==2 && access("/dev/dri", F_OK)<0 && errno==ENOENT, "offline only");
    const std::string mode = argv[1];
    const bool desktop = mode=="reference" || mode=="desktop";
    const bool pixels = mode=="reference" || mode=="software-es";
    const bool listed = !desktop;
    require(pixels || mode=="updated" || mode=="desktop", "mode");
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
    GLuint vao{}, objects[1]{}, buffers[1]{};
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    GLuint p = program(desktop);
    glUseProgram(p);
    glEnable(GL_RASTERIZER_DISCARD);
    glGenBuffers(1,buffers);
    glGenTransformFeedbacks(1,objects);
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
    using Draw = void (APIENTRY *)(GLenum,GLuint);
    using Multi = void (APIENTRY *)(GLenum,GLuint,GLsizei);
    auto draw = reinterpret_cast<Draw>(eglGetProcAddress(desktop ?
        "glDrawTransformFeedback" : "glDrawTransformFeedbackEXT"));
    auto multi = reinterpret_cast<Multi>(eglGetProcAddress(desktop ?
        "glDrawTransformFeedbackInstanced" : "glDrawTransformFeedbackInstancedEXT"));
    require(draw && multi,"entry points");
    const auto gs = geometry(desktop);
    GLuint input{},image{},fbo{};
    Data zeros{};
    glGenBuffers(1,&input);
    glBindBuffer(GL_ARRAY_BUFFER,input);
    glBufferData(GL_ARRAY_BUFFER,sizeof(zeros),zeros.data(),GL_STATIC_DRAW);
    glVertexAttribIPointer(0,1,GL_UNSIGNED_INT,4,nullptr);
    glEnableVertexAttribArray(0);
    glGenTextures(1,&image);
    glBindTexture(GL_TEXTURE_2D,image);
    glTexStorage2D(GL_TEXTURE_2D,1,GL_R32UI,8,4);
    glBindImageTexture(0,image,0,GL_FALSE,0,GL_WRITE_ONLY,GL_R32UI);
    glGenFramebuffers(1,&fbo);
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,image,0);
    require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"image fbo");
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    check("setup");
    auto capture = [&](unsigned count) {
        glUseProgram(p);
        glEnable(GL_RASTERIZER_DISCARD);
        prepare(0);
        glBeginTransformFeedback(GL_POINTS);
        glDrawArrays(GL_POINTS,0,count);
        glEndTransformFeedback();
        glBindTransformFeedback(GL_TRANSFORM_FEEDBACK,0);
        glDisable(GL_RASTERIZER_DISCARD);
        glUseProgram(gs);
        check("capture");
    };
    unsigned cases=0, words=0;
    auto test = [&](const char *label, unsigned count, unsigned instances, auto submit) {
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,8,4,GL_RED_INTEGER,GL_UNSIGNED_INT,initial.data());
        check("upload");
        std::fprintf(stderr,"GS_BEGIN %s count=%u instances=%u\n",label,count,instances);
        submit();
        glMemoryBarrier(GL_ALL_BARRIER_BITS);
        glFinish();
        check(label);
        if (pixels) {
            std::array<GLuint,128> rgba{};
            glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);
            glReadPixels(0,0,8,4,GL_RGBA_INTEGER,GL_UNSIGNED_INT,rgba.data());
            glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
            check("read");
            for (unsigned y=0;y<4;++y) for (unsigned x=0;x<8;++x) {
                const GLuint expected=x<count && y<instances ? 0xabc00000u+256*y+x : sentinel;
                const GLuint value=rgba[4*(8*y+x)];
                if (value!=expected)
                    std::fprintf(stderr,"%s (%u,%u) %08x expected %08x\n",label,x,y,value,expected);
                require(value==expected,"texel");
                ++words;
            }
        }
        ++cases;
    };
    capture(5);
    test("ordinary",5,1,[&]{ glDrawArrays(GL_POINTS,0,5); });
    test("replay",5,1,[&]{ draw(GL_POINTS,objects[0]); });
    test("ordinary3",5,3,[&]{ glDrawArraysInstanced(GL_POINTS,0,5,3); });
    test("replay3",5,3,[&]{ multi(GL_POINTS,objects[0],3); });
    test("zero",5,0,[&]{ multi(GL_POINTS,objects[0],0); });
    capture(2);
    test("replaced",2,2,[&]{ multi(GL_POINTS,objects[0],2); });
    capture(0);
    test("empty",0,1,[&]{ draw(GL_POINTS,objects[0]); });
    test("after",5,1,[&]{ glDrawArrays(GL_POINTS,0,5); });
    require(cases==8 && words==(pixels?256u:0u),"totals");
    glUseProgram(0);
    glDeleteProgram(gs);
    glDeleteProgram(p);
    glDeleteVertexArrays(1,&vao);
    glDeleteTransformFeedbacks(1,objects);
    glDeleteBuffers(1,buffers);
    glDeleteBuffers(1,&input);
    glDeleteFramebuffers(1,&fbo);
    glDeleteTextures(1,&image);
    check("cleanup");
    require(eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT) &&
            eglDestroySurface(d,surface) && eglDestroyContext(d,c) && eglTerminate(d), "cleanup EGL");
    std::printf("GS_DONE mode=%s cases=%u readback_words=%u\n",mode.c_str(),cases,words);
}
