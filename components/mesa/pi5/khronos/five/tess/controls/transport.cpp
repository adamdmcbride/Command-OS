// SPDX-License-Identifier: MIT
// Offscreen reference. A different readback for every vec4 detects permutations
// that disappear when all outputs contribute to a single commutative checksum.
#include "context.hpp"
#include <array>
using std::string;
using std::to_string;
static void attach(GLuint p, GLenum type, const string &source) {
    const GLuint s = glCreateShader(type);
    const char *text = source.c_str();
    glShaderSource(s,1,&text,nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if (!ok) {
        char log[2048]{};
        glGetShaderInfoLog(s,sizeof log,nullptr,log);
        std::fprintf(stderr,"COMPILE stage=%x %s\n",type,log);
    }
    CHECK(ok);
    glAttachShader(p,s);
    glDeleteShader(s);
}
static constexpr int side = 8;
static void target() {
    GLuint vao,buf,tex,fbo;
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    glGenBuffers(1,&buf);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,buf);
    float data[128];
    for (int j=0;j<128;++j) data[j]=5+3*j;
    glBufferData(GL_SHADER_STORAGE_BUFFER,sizeof data,data,GL_STATIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,buf);
    glGenTextures(1,&tex);
    glBindTexture(GL_TEXTURE_2D,tex);
    glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA32UI,side,side);
    glGenFramebuffers(1,&fbo);
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glViewport(0,0,side,side);
    glPatchParameteri(GL_PATCH_VERTICES,1);
    CHECK(glGetError()==GL_NO_ERROR);
}
static GLuint program(bool es,int edge,int width,bool swap) {
    const string ver=es?"#version 320 es\nprecision highp float;precision highp int;\n":"#version 460 core\n";
    std::array<string,4> decl{ver,ver+"layout(vertices=1) out;",
        ver+"layout(triangles,equal_spacing,ccw) in;",ver+"layout(location=0) out highp uvec4 color;"};
    std::array<string,4> body{};
    body[1]="gl_TessLevelOuter[0]=gl_TessLevelOuter[1]=gl_TessLevelOuter[2]=gl_TessLevelInner[0]=1.0;";
    body[2]="gl_Position=vec4(gl_TessCoord.yz*4.0-1.0,0.0,1.0);";
    decl[edge]+="layout(std430,binding=0) readonly buffer Data { highp vec4 payload[]; };";
    decl[edge+1]+="uniform highp int pick;";
    body[edge+1]+="highp vec4 value=vec4(0.0);";
    for (int i=0;i<width;++i) {
        string v="v"+to_string(i), k=to_string(i);
        decl[edge]+=(edge==2?"flat out ":"out ")+string("highp vec4 ")+v+(edge==1?"[];":";");
        decl[edge+1]+=(edge==2?"flat in ":"in ")+string("highp vec4 ")+v+(edge==2?";":"[];");
        int source=swap && i<2 ? 1-i : i;
        body[edge]+=v+(edge==1?"[gl_InvocationID]":"")+"=floor(payload["+to_string(source)+"]+"+
            (edge==0?"float(gl_VertexID)":"float(gl_PrimitiveID)") + ");";
        body[edge+1]+="if(pick=="+k+")value="+v+(edge==2?";":"[0];");
    }
    if (edge==0) {
        decl[1]+="out highp vec4 relay[];";
        body[1]+="relay[gl_InvocationID]=value;";
        decl[2]+="in highp vec4 relay[];";
        body[2]+="highp vec4 value=relay[0];";
    }
    if (edge<2) {
        decl[2]+="flat out highp vec4 result;";
        body[2]+="result=value;";
        decl[3]+="flat in highp vec4 result;";
        body[3]+="color=uvec4(result);";
    } else body[3]+="color=uvec4(value);";
    GLuint p=glCreateProgram();
    const GLenum stages[]={GL_VERTEX_SHADER,GL_TESS_CONTROL_SHADER,GL_TESS_EVALUATION_SHADER,GL_FRAGMENT_SHADER};
    for(int s=0;s<4;++s) attach(p,stages[s],decl[s]+"void main(){"+body[s]+"}");
    glLinkProgram(p);
    GLint ok=0;
    glGetProgramiv(p,GL_LINK_STATUS,&ok);
    if (!ok) {
        char log[2048]{};
        glGetProgramInfoLog(p,sizeof log,nullptr,log);
        std::fprintf(stderr,"LINK edge=%d width=%d %s\n",edge,width,log);
    }
    CHECK(ok);
    return p;
}
static unsigned test(bool es,int edge,int w,bool swap) {
    GLuint p=program(es,edge,w,swap);
    glUseProgram(p);
    GLint loc=glGetUniformLocation(p,"pick");
    CHECK(loc>=0);
    unsigned mismatches=0;
    for(int k=0;k<w;++k) {
        const GLuint sentinel[4]={1,2,3,4};
        glClearBufferuiv(GL_COLOR,0,sentinel);
        glUniform1i(loc,k);
        glDrawArrays(GL_PATCHES,0,1);
        GLuint pixels[side*side*4]{};
        glReadPixels(0,0,side,side,GL_RGBA_INTEGER,GL_UNSIGNED_INT,pixels);
        CHECK(glGetError()==GL_NO_ERROR);
        for (int j=0;j<side*side*4;++j) {
            GLuint expected=5+3*(4*k+j%4);
            mismatches+=pixels[j]!=expected;
            int actual=swap && k<2?1-k:k;
            if (pixels[j]!=GLuint(5+3*(4*actual+j%4))) {
                std::fprintf(stderr,"BAD edge=%d width=%d pick=%d word=%d actual=%u expected=%u\n",
                             edge,w,k,j,pixels[j],expected);
                std::exit(1);
            }
        }
    }
    glUseProgram(0);
    glDeleteProgram(p);
    CHECK(glGetError()==GL_NO_ERROR && mismatches==(swap?2*side*side*4:0));
    std::printf("TRANSFER edge=%d width=%d swap=%d mismatches=%u\n",edge,w,int(swap),mismatches);
    return unsigned(w)*side*side;
}
int main(int argc,char **argv) {
    std::setvbuf(stdout,nullptr,_IOLBF,0);
    CHECK(argc==2 || (argc==3 && string(argv[2])=="extra"));
    bool es=string(argv[1])=="es";
    CHECK(es || string(argv[1])=="gl");
    for (auto key:{"MESA_GL_VERSION_OVERRIDE","MESA_GLES_VERSION_OVERRIDE","MESA_GLSL_VERSION_OVERRIDE",
                  "MESA_EXTENSION_OVERRIDE","MESA_NO_ERROR","MESA_SHADER_READ_PATH","LD_AUDIT"})
        CHECK(!std::getenv(key));
    unsigned pixels=0;
    {
        Context ctx(es);
        auto version=reinterpret_cast<const char *>(glGetString(GL_VERSION));
        auto shader=reinterpret_cast<const char *>(glGetString(GL_SHADING_LANGUAGE_VERSION));
        CHECK(version && shader);
        std::printf("PROVIDER %s %s %s\n",glGetString(GL_RENDERER),version,shader);
        CHECK(string(version).find(es?"OpenGL ES 3.2":"4.6")==0);
        CHECK(string(shader).find(es?"OpenGL ES GLSL ES 3.20":"4.60")==0);
        if(!es) {
            GLint flags=0;
            glGetIntegerv(GL_CONTEXT_PROFILE_MASK,&flags);
            CHECK(flags&GL_CONTEXT_CORE_PROFILE_BIT);
        }
        for(auto id:{GL_MAX_TESS_CONTROL_INPUT_COMPONENTS,GL_MAX_TESS_CONTROL_OUTPUT_COMPONENTS,
                     GL_MAX_TESS_EVALUATION_INPUT_COMPONENTS,GL_MAX_TESS_EVALUATION_OUTPUT_COMPONENTS}){
            GLint limit=0;
            glGetIntegerv(id,&limit);
            std::printf("LIMIT %x %d\n",id,limit);
        }
        target();
        if (argc==3) {
            std::puts("EXTRA 32 user vectors plus gl_Position");
            test(es,2,32,false);
            return 0;
        }
        for(int edge:{0,1,2}) {
            for(int w:{8,15,16,17,31,32,16}) {
                // The last edge also writes a four-component gl_Position.
                if (edge==2 && w==32) continue;
                pixels+=test(es,edge,w,false);
            }
            test(es,edge,17,true);
        }
    }
    CHECK(pixels==23872);
    std::printf("PASS %s pixels=%u negative=3\n",argv[1],pixels);
}
