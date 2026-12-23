#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <cassert>
static std::string file(const char* path) {
    std::ifstream in(path);
    assert(in);
    return {std::istreambuf_iterator<char>(in),{}};
}
int main(int argc,char **argv) {
    std::string prec="precision "+std::string(argv[1])+" float;\n";
    prec+="#ifdef GL_FRAGMENT_PRECISION_HIGH\n#define HIGHP_OR_DEFAULT highp\n#else\n#define HIGHP_OR_DEFAULT\n#endif\n";
    auto vs=prec+file("light-phong.vert");
    auto fs=prec+"const vec4 MaterialDiffuse=vec4(0.,0.,1.,1.);\n"+file("light-phong.frag");
    fs.replace(fs.find("$DO_LIGHTS$"),11,"gl_FragColor=compute_color(vec4(0.,1.,0.,1.),vec4(.8,.8,.8,1.));");
    if(!std::strcmp(argv[2],"flat"))fs=prec+"void main(){gl_FragColor=vec4(1.);}";
    if(!std::strcmp(argv[2],"nodiv"))fs.replace(fs.find("/vertex_position.w"),18,"");
    if(!std::strcmp(argv[2],"nonorm"))
        for(size_t pos; (pos=fs.find("normalize("))!=fs.npos;)fs.erase(pos,9);
    std::string name=argv[2];
    if(name=="terrain" || name=="light-refract" || name=="shadow" ||
       name=="ideas-logo" || name=="jellyfish" || name=="bump-normals" ||
       name=="desktop" || name=="pulsar" || name=="light-basic") {
        vs=prec+file((name+".vert").c_str());
        fs=prec+file(name=="pulsar" || name=="light-basic" ? "light-basic-tex.frag" : (name+".frag").c_str());
    } else if(name=="effect2d") {
        vs=prec+file("effect-2d.vert");
        fs=prec+file("effect-2d-convolution.frag");
        std::string body="result=vec4(0.);\n";
        // Default 3x3 identity kernel from scene-effect-2d.cpp.
        for (int y=-1;y<=1;++y) for (int x=-1;x<=1;++x) {
            auto scale=x==0 && y==0 ? "1.0" : "0.0";
            body+="result+=texture2D(Texture0,TextureCoord+vec2("+std::to_string(x)+
                  ".0/1920.0,"+std::to_string(y)+".0/1080.0))*"+scale+";\n";
        }
        const std::string marker="$CONVOLUTION$";
        fs.replace(fs.find(marker),marker.size(),body);
    } else {
        assert(name=="full" || name=="nodiv" || name=="nonorm" || name=="flat");
    }
    const std::string light="const vec4 LightSourcePosition=vec4(0.,1.,0.,1.);\n";
    const std::string mat="const vec4 MaterialDiffuse=vec4(0.,0.,1.,1.);\n";
    if(name=="light-refract") fs=prec+light+"const float RefractiveIndex=0.66;\n"+file("light-refract.frag");
    if(name=="bump-normals") fs=prec+light+"const vec3 LightSourceHalfVector=vec3(0.,1.,1.);\n"+file("bump-normals.frag");
    if(name=="shadow" || name=="light-basic") vs=prec+light+mat+file((name+".vert").c_str());
    std::string prefix=std::string(argv[3])+"/"+argv[1]+"."+argv[2];
    std::ofstream(prefix+".vert")<<vs;
    std::ofstream(prefix+".frag")<<fs;
}
