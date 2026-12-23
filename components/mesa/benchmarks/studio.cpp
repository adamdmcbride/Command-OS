// Consume the Studio demo1 log after the operator has verified its inputs,
// live Vulkan mappings, thermal data, process exit and scratch cleanup.
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <zlib.h>

namespace {
using std::string;

void require(bool ok, const string &reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Run {
    double fps;
    long long p99, worst, frames, calls, draws;
};

enum class Platform { StockPi, Command };

// Each supervised log contains its own compressed player channel. Read it
// from that record so a desktop-only run cannot supply a Gamescope score.
string playerChannel(const string &encoded) {
    static const string alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    require(!encoded.empty() && encoded.size()<=4194304 && encoded.size()%4==0,
            "Invalid player channel length");
    string packed;
    unsigned bits=0, value=0, pad=0;
    for(char c:encoded) {
        if(c=='=') {++pad; continue;}
        auto k=alphabet.find(c);
        require(k!=string::npos && !pad, "Invalid base64");
        value=(value<<6)|unsigned(k);
        bits+=6;
        if(bits>=8) {
            bits-=8;
            packed.push_back(char((value>>bits)&255));
        }
    }
    require(pad<=2 && bits==2*pad && !(value&((1u<<bits)-1)), "Bad base64 padding");
    string decoded(4194304,'\0');
    z_stream z{};
    z.next_in=reinterpret_cast<Bytef*>(packed.data());
    z.avail_in=static_cast<uInt>(packed.size());
    z.next_out=reinterpret_cast<Bytef*>(decoded.data());
    z.avail_out=static_cast<uInt>(decoded.size());
    require(inflateInit2(&z,16+MAX_WBITS)==Z_OK,"Cannot initialize gzip");
    const int status=inflate(&z,Z_FINISH);
    const bool complete=status==Z_STREAM_END && !z.avail_in;
    decoded.resize(z.total_out);
    inflateEnd(&z);
    require(complete,"Incomplete or oversized gzip payload");
    return decoded;
}

string supervised(const char *file,bool command) {
    std::ifstream log(file);
    require(log.good(),file);
    const string prefix=command?"CHANNEL command.log ":"CHANNEL stock.log ";
    string payload,display,identity,started,window,last;
    int previous=-1,matches=0;
    bool accepted=false,exitOK=false,playerOK=false,backend=false;
    for(string line;std::getline(log,line);) {
        last=line;
        if(line.starts_with("CHANNEL ")) {
            if(line.starts_with(prefix)) {
                require(payload.empty(),"Duplicate player channel");
                payload=playerChannel(line.substr(prefix.size()));
            }
            continue;
        }
        require(!line.starts_with("STOP ") && !line.starts_with("GUARD ") &&
                !line.starts_with("POST_FAILED") && !line.starts_with("CLEANUP_FAILED"),
                "Supervisor failed");
        if(line.starts_with("ACCEPTED ")) {
            require(!accepted && line==(command?"ACCEPTED command throughput":"ACCEPTED stock off"),
                    "Unexpected platform or graph policy");
            accepted=true;
        }
        if(!command) {
            require(!line.starts_with("GS_") && !line.starts_with("PRIVATE_DISPLAY ") &&
                    line.find("Starting Xwayland on ")==string::npos,"Gamescope on stock");
            if(line.starts_with("MAP_MATCH stock ")) ++matches;
            if(line.starts_with("END stock off ") && line.ends_with(" rc=0")) exitOK=true;
            continue;
        }
        if(line.starts_with("GS_MAP_MATCH ")) {
            std::smatch m;
            static const std::regex pattern(
                R"(GS_MAP_MATCH gamescope=([1-9][0-9]*) xwayland=([1-9][0-9]*) display=(:[1-9][0-9]*) player=([1-9][0-9]*) tick=([0-9]+))");
            require(std::regex_match(line,m,pattern),"Malformed Gamescope map");
            string ids=line.substr(0,line.find(" tick="));
            int tick=std::stoi(m[5]);
            require((!matches || ids==identity) && tick>previous &&
                    m[1]!=m[2] && m[2]!=m[4] && m[1]!=m[4],"Unstable display or process");
            identity=ids;
            display=m[3];
            previous=tick;
            ++matches;
        }
        if(line.starts_with("GS_EXIT ")) {
            require(!exitOK && line.starts_with("GS_EXIT 0 "),"Compositor failed");
            exitOK=true;
        }
        if(line.starts_with("PLAYER_EXIT ")) {
            require(!playerOK && line=="PLAYER_EXIT 0","Studio failed");
            playerOK=true;
        }
        if(line.find("Post-Initted Wayland backend")!=string::npos) backend=true;
        const string marker="Starting Xwayland on ";
        if(auto i=line.find(marker);i!=string::npos) {
            require(started.empty(),"Xwayland restarted");
            started=line.substr(i+marker.size());
        }
        if(line.starts_with("PRIVATE_DISPLAY ")) {
            require(window.empty(),"Ambiguous client display");
            window=line.substr(16);
        }
    }
    require(log.eof() && last=="LOCKS_CLOSED acquired=1 result=0" &&
            accepted && exitOK && !payload.empty(),"Missing accepted supervisor record");
    if(command) require(matches>=2 && playerOK && backend && display==started && display==window,
                        "Missing Gamescope route proof");
    else require(matches>0,"Missing stock mapping");
    return payload;
}

Run read(const char *file, Platform platform) {
    const bool command = platform == Platform::Command;
    std::istringstream input(supervised(file,command));
    std::map<string,string> rows, fields;
    for (string line; std::getline(input,line);) {
        require(!line.starts_with("GRAPH_WSI ") && !line.starts_with("GRAPH_SWAP ") &&
                !line.starts_with("Q_EDGES ") && !line.starts_with("Q_CPU "),
                "Diagnostic player must be reported separately");
        for (string key : {"Q_START", "Q_READY", "Q_MEASURE", "Q_CONFIG", "Q_LAST"}) {
            if (line.starts_with(key+" "))
                require(rows.emplace(key,line.substr(key.size()+1)).second, "Duplicate "+key);
        }
    }
    require(input.eof() && rows.size()==5, "Incomplete log");
    auto &start = rows.at("Q_START");
    require(start.starts_with(command ? "active " : "measuring ") &&
            start.ends_with("vsync=0 cap=0 size=(640, 360) scale=1.0 taa=false") &&
            start.find(command ? "V3DV Mesa Mesa 27.0.0-devel (git-5040b58efe)" :
                                 "V3DV Mesa Mesa 26.2.8-1~bpo13+0~rpt1") != string::npos,
            "Driver, graph or settings mismatch");
    require(rows.at("Q_READY")=="x11 640x360 lean" &&
            rows.at("Q_CONFIG")=="world_cache=false traced_sun=false shadow_atlas=8192 soft=1" &&
            rows.at("Q_LAST").find("\"adjustments\": 0,")!=string::npos, "Quality mismatch");
    std::istringstream data(rows.at("Q_MEASURE"));
    for (string kv; data >> kv;) {
        const auto i=kv.find('=');
        require(i!=string::npos && fields.emplace(kv.substr(0,i),kv.substr(i+1)).second,
                "Bad or duplicate measurement field");
    }
    auto count = [&](const string &key) {
        const auto &s=fields.at(key);
        require(!s.empty() && s.find_first_not_of("0123456789")==string::npos, key);
        return std::stoll(s);
    };
    size_t pos=0;
    const double fps=std::stod(fields.at("fps"),&pos);
    Run r{fps,count("p99us"),count("worstus"),count("n"),count("calls"),count("draws")};
    require(pos==fields.at("fps").size() && std::isfinite(fps) && fps>0 &&
            r.frames/fps>5.5 && r.frames/fps<6.5 && r.p99>0 && r.worst>=r.p99 &&
            r.draws>0 && std::abs(r.draws-r.frames)<=1, "Timing mismatch");
    require(fields.at("native")=="true" && fields.at("taa")=="false" &&
            fields.at("uncapped")=="true" && count("hidden")==0 && count("missed")==0 &&
            r.calls==(command?r.draws:0) &&
            (command ? fields.at("throughput")=="true" :
            (fields.at("throughput")=="<null>" || fields.at("throughput")=="false")),
            "Pacing, focus or graph mismatch");
    return r;
}
}

int main(int argc,char **argv) try {
    require(argc==3,"studio PI_DESKTOP_OFF/log/out COMMAND_GAMESCOPE_THROUGHPUT/log/out");
    const Run runs[]={read(argv[1],Platform::StockPi),read(argv[2],Platform::Command)};
    const char *labels[]={"Raspberry Pi OS desktop, graph off","Command OS Gamescope, graph throughput"};
    std::cout<<"| System | FPS | vs Pi OS | p99 ms | Worst ms | Intervals | Calls / draws |\n"
               "|---|---:|---:|---:|---:|---:|---:|\n"<<std::fixed;
    for(int i=0;i<2;++i) {
        auto r=runs[i];
        std::cout<<"| "<<labels[i]<<" | "<<std::setprecision(2)<<r.fps<<" | "
                 <<std::showpos<<100*(r.fps/runs[0].fps-1)<<std::noshowpos<<"% | "
                 <<std::setprecision(3)<<r.p99/1000.<<" | "<<r.worst/1000.<<" | "
                 <<r.frames<<" | "<<r.calls<<" / "<<r.draws<<" |\n";
    }
    return 0;
} catch (const std::exception &e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
