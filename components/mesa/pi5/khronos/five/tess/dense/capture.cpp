// SPDX-License-Identifier: MIT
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
#include <vector>

static GLuint program(bool es, unsigned vectors, unsigned take, bool swap) {
    const string header = es ? "#version 320 es\nprecision highp float;precision highp int;\n"
                             : "#version 460 core\n";
    string v = header+"uniform highp float seed;", c = header+"layout(vertices=1) out;",
           t = header+"layout(triangles,equal_spacing,ccw) in;";
    t+="uniform highp int start;";
    string vs = "gl_Position=vec4(0.,0.,0.,1.);",
           cs = "gl_out[gl_InvocationID].gl_Position=gl_in[0].gl_Position;"
                "gl_TessLevelOuter[0]=gl_TessLevelOuter[1]=gl_TessLevelOuter[2]=gl_TessLevelInner[0]=1.;",
           ts = "gl_Position=gl_in[0].gl_Position+vec4(gl_TessCoord.yz,0.,0.);"
                "highp float delta=1000.*(gl_TessCoord.y+2.*gl_TessCoord.z);";
    std::vector<string> names;
    for (unsigned i=0;i<take;++i) {
        t+="out highp vec4 t"+to_string(i)+";";
        names.push_back("t"+to_string(i));
    }
    for (unsigned i=0; i+1<vectors; ++i) {
        string k=to_string(i);
        v += "out highp vec4 v"+k+";";
        c += "in highp vec4 v"+k+"[];out highp vec4 c"+k+"[];";
        t += "in highp vec4 c"+k+"[];";
        vs += "v"+k+"=vec4(0.,1.,2.,3.)+(seed+"+to_string(4*i)+".);";
        cs += "c"+k+"[gl_InvocationID]=v"+k+"[0]+vec4(4.);";
        for (unsigned j=0;j<take;++j)
            ts += "if(start=="+to_string(int(i)-int(j))+") t"+to_string(j)+"=c"+
                  to_string(swap && i<2 ? 1-i : i)+"[0]+vec4(delta);";
    }
    names.push_back("gl_Position");
    std::vector<const char*> pointers;
    for (const auto &name : names) pointers.push_back(name.c_str());
    GLuint p=glCreateProgram();
    attach(p,GL_VERTEX_SHADER,v+"void main(){"+vs+"}");
    attach(p,GL_TESS_CONTROL_SHADER,c+"void main(){"+cs+"}");
    attach(p,GL_TESS_EVALUATION_SHADER,t+"void main(){"+ts+"}");
    attach(p,GL_FRAGMENT_SHADER,header+"layout(location=0) out highp vec4 color;void main(){color=vec4(1.);}");
    glTransformFeedbackVaryings(p,pointers.size(),pointers.data(),GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(p);
    GLint ok=0;
    glGetProgramiv(p,GL_LINK_STATUS,&ok);
    if (!ok) {
        char msg[2048]{};
        glGetProgramInfoLog(p,sizeof msg,nullptr,msg);
        std::fprintf(stderr,"LINK width=%u %s\n",vectors,msg);
    }
    CHECK(ok);
    return p;
}

static unsigned capture(bool es,unsigned vectors,unsigned first,unsigned take,bool swap) {
    const unsigned stride=4*(take+1), count=6*stride, pad=64;
    std::vector<float> initial(count+2*pad);
    for (unsigned i=0; i<initial.size(); ++i) initial[i]=-float(i+1);
    GLuint p=program(es,vectors,take,swap), buf, query;
    glUseProgram(p);
    GLint seed=glGetUniformLocation(p,"seed");
    GLint offset=glGetUniformLocation(p,"start");
    CHECK(seed>=0 && offset>=0);
    glUniform1i(offset,first);
    glGenBuffers(1,&buf);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buf);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER,4*initial.size(),initial.data(),GL_STREAM_READ);
    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,0,buf,4*pad,4*count);
    glGenQueries(1,&query);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN,query);
    glBeginTransformFeedback(GL_TRIANGLES);
    for (int draw=0;draw<2;++draw) {
        glUniform1f(seed,30.f+draw*3000);
        glDrawArrays(GL_PATCHES,0,1);
    }
    glEndTransformFeedback();
    glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
    CHECK(glGetError()==GL_NO_ERROR);
    auto fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    CHECK(fence);
    GLenum result=glClientWaitSync(fence,GL_SYNC_FLUSH_COMMANDS_BIT,1000000000);
    CHECK(result==GL_ALREADY_SIGNALED || result==GL_CONDITION_SATISFIED);
    glDeleteSync(fence);
    GLuint produced=0;
    glGetQueryObjectuiv(query,GL_QUERY_RESULT,&produced);
    CHECK(produced==2);
    auto ptr=static_cast<const float*>(glMapBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,0,
                                                4*initial.size(),GL_MAP_READ_BIT));
    CHECK(ptr);
    for (unsigned i=0;i<pad;++i) {
        CHECK(ptr[i]==initial[i]);
        CHECK(ptr[i+count+pad]==initial[i+count+pad]);
    }
    unsigned mismatches=0;
    for (unsigned draw=0;draw<2;++draw) {
        unsigned mask=0;
        for (unsigned row=0;row<3;++row) {
            auto start=ptr+pad+(3*draw+row)*stride;
            auto pos=start+stride-4;
            CHECK((pos[0]==0 || pos[0]==1) && (pos[1]==0 || pos[1]==1));
            CHECK(pos[0]+pos[1]<=1 && pos[2]==0 && pos[3]==1);
            unsigned corner=unsigned(pos[0]+2*pos[1]);
            mask |= 1u<<corner;
            for (unsigned k=0;k<stride-4;++k) {
                const unsigned base=34+first*4+3000*draw+1000*corner;
                mismatches+=start[k]!=float(base+k);
                CHECK(start[k]==float(base+(swap && !first && k<8 ? (k^4u) : k)));
            }
        }
        CHECK(mask==7);
    }
    CHECK(mismatches==(swap && !first ? 48u : 0u));
    CHECK(glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER));
    glDeleteQueries(1,&query);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,0);
    glDeleteBuffers(1,&buf);
    glUseProgram(0);
    glDeleteProgram(p);
    CHECK(glGetError()==GL_NO_ERROR);
    std::printf("CAPTURE width=%u first=%u stride=%u primitives=%u words=%u guards=%u swap=%d mismatches=%u\n",
                vectors,first,stride,produced,count,2*pad,int(swap),mismatches);
    return count;
}
int main(int argc,char **argv) {
    CHECK(argc==2 && (string(argv[1])=="gl" || string(argv[1])=="es"));
    bool es=string(argv[1])=="es";
    Context context(es);
    std::printf("PROFILE %s %s %s\n",glGetString(GL_RENDERER),glGetString(GL_VERSION),
                glGetString(GL_SHADING_LANGUAGE_VERSION));
    for (GLenum id : {GL_MAX_VERTEX_OUTPUT_COMPONENTS,GL_MAX_TESS_CONTROL_INPUT_COMPONENTS,
                      GL_MAX_TESS_CONTROL_OUTPUT_COMPONENTS,GL_MAX_TESS_EVALUATION_INPUT_COMPONENTS,
                      GL_MAX_TESS_EVALUATION_OUTPUT_COMPONENTS,GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS}) {
        GLint value=0;
        glGetIntegerv(id,&value);
        std::printf("LIMIT %x %d\n",id,value);
        #ifdef REFERENCE_SLICES
        if (id==GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS) { CHECK(value>=64);continue; }
        #endif
        CHECK(value>=128);
    }
    GLuint vao,fbo,rb;
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    glGenFramebuffers(1,&fbo);
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glGenRenderbuffers(1,&rb);
    glBindRenderbuffer(GL_RENDERBUFFER,rb);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,8,8);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glEnable(GL_RASTERIZER_DISCARD);
    glPatchParameteri(GL_PATCH_VERTICES,1);
    unsigned words=0, passes=0;
    for (int test : {15,16,17,30,31,32,15,-17}) {
        const bool swap=test<0;
        unsigned n=swap ? 17u : unsigned(test);
        for (unsigned first=0;first<n-1;) {
            unsigned take=n-1-first;
#ifdef REFERENCE_SLICES
            if(take>15) take=15;
#endif
            words+=capture(es,n,first,take,swap);
            first+=take;
            ++passes;
        }
    }
    CHECK(words==4152+24*(passes-8));
    glDeleteFramebuffers(1,&fbo);
    glDeleteRenderbuffers(1,&rb);
    glDeleteVertexArrays(1,&vao);
    CHECK(glGetError()==GL_NO_ERROR);
    std::printf("PASS %s draws=%u words=%u guards=%u negative=1\n",argv[1],2*passes,words,128*passes);
}
