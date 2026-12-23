static int interfaces(bool old) {
    int errors=0,linked=0;
    for(auto stage:{GL_TESS_CONTROL_SHADER,GL_TESS_EVALUATION_SHADER})
    for(bool input:{true,false})
    for(int n:{16,17,31,32,33}){
        bool control=stage==GL_TESS_CONTROL_SHADER;
        std::string text="#version 450 core\n";
        text+=control?"layout(vertices=3) out;\n":"layout(triangles) in;\n";
        std::string body;
        if(input)text+="layout(std430,binding=0) buffer Acc { vec4 sum; };\n";
        for(int k=0;k<n;k++){
            auto name="a"+std::to_string(k);
            text+=std::string(input?"in ":"out ")+"vec4 "+name+((control||input)?"[]":"")+";\n";
            if(input) body+="sum+="+name+"[1];";
            else body+=name+(control?"[gl_InvocationID]":"")+"=vec4("+std::to_string(k)+");";
        }
        text+="void main(){"+body+"}";
        const char *src=text.c_str();
        GLuint p=glCreateShaderProgramv(stage,1,&src);
        GLint ok=0;
        if(!p||glGetError())fail("separable creation");
        glGetProgramiv(p,GL_LINK_STATUS,&ok);
        bool want=n<=(old?16:32);
        printf("SEPARATE %s %s %d %d\n",control?"TCS":"TES",input?"in":"out",n,ok);
        if(bool(ok)!=want){
            char msg[1024]={};
            glGetProgramInfoLog(p,sizeof msg,nullptr,msg);
            fprintf(stderr,"unexpected %s n=%d %s\n",input?"input":"output",n,msg);
            ++errors;
        }
        linked+=ok;
        glDeleteProgram(p);
    }
    printf("SEPARATE linked=%d refused=%d errors=%d\n",linked,20-linked,errors);
    return errors;
}
