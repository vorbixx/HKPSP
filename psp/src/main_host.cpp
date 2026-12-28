#include "../include/platform.hpp"
#include "draw_list.hpp"
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <cmath>

int main(int argc,char** argv){
    try{
        hkpsp::HostOptions options;
        for(int i=1;i<argc;++i){
            const std::string arg=argv[i];
            if(arg=="--self-test"){hkpsp::checkDrawList();std::cout<<"Projection contracts: flat, rotated, opacity, culling passed\n";return 0;}
            if(arg=="--check-asset"){
                if(i+2>=argc)throw std::runtime_error("Required: --check-asset room|animation|texture FILE");
                const std::string kind=argv[++i],path=argv[++i];
                if(kind=="room")hkpsp::readRoom(path);
                else if(kind=="animation")hkpsp::readAnimation(path);
                else if(kind=="texture")hkpsp::readTexture(path,true);
                else throw std::runtime_error("Unknown asset kind: "+kind);
                std::cout<<"Asset valid: "<<kind<<'\n';return 0;
            }
            if(arg=="--fast"){options.realtime=false;continue;}
            if(arg=="--menus"){options.menus=true;continue;}
            if(arg=="--room-ge"){options.roomGe=true;continue;}
            if(arg=="--autofight"){options.autofight=true;continue;}
            if(arg=="--no-raster"){options.raster=false;continue;}
            if(arg=="--wait-for-replay-control"){options.waitForReplayControl=true;continue;}
            if(arg=="--replay-spirit-fixture"){options.replaySpiritFixture=true;continue;}
            if(arg=="--captures-only"){options.capturesOnly=true;continue;}
            if(arg=="--pose"||arg=="--start-pose"){
                if(options.fixedPose||options.startPose)throw std::runtime_error("Only one pose may be supplied");
                if(i+4>=argc||std::string(argv[i+1])!="hero"||std::string(argv[i+3])!="camera")
                    throw std::runtime_error("Required: "+arg+" hero X,Y camera X,Y");
                const auto pair=[](const std::string& text,float& x,float& y){
                    const auto comma=text.find(',');std::size_t a=0,b=0;
                    if(comma==std::string::npos)throw std::runtime_error("Pose requires X,Y");
                    x=std::stof(text.substr(0,comma),&a);y=std::stof(text.substr(comma+1),&b);
                    if(a!=comma||b!=text.size()-comma-1||!std::isfinite(x)||!std::isfinite(y))
                        throw std::runtime_error("Invalid pose coordinates");
                };
                pair(argv[i+2],options.pose.heroX,options.pose.heroY);
                pair(argv[i+4],options.pose.cameraX,options.pose.cameraY);
                options.fixedPose=arg=="--pose";options.startPose=!options.fixedPose;options.pose.mortal=std::getenv("HKPSP_MORTAL")!=nullptr;i+=4;continue;
            }
            if(i+1>=argc)throw std::runtime_error("Missing value for "+arg);
            const std::string value=argv[++i];
            if(arg=="--assets")options.assets=value;
            else if(arg=="--data")options.data=value;
            else if(arg=="--source")options.source=value;
            else if(arg=="--output")options.output=value;
            else if(arg=="--replay")options.replay=value;
            else if(arg=="--ui-replay"){options.uiReplay=value;options.menus=true;}
            else if(arg=="--save")options.save=value;
            else if(arg=="--replay-start")options.replayStart=value;
            else if(arg=="--replay-clock-phase")options.replayPhase=value;
            else if(arg=="--replay-unscaled-deltas")options.replayDeltas=value;
            else if(arg=="--frames"||arg=="--every"||arg=="--state-interval"){
                std::size_t end=0;const auto number=std::stoul(value,&end);
                if(end!=value.size()||!number||number>1000000)throw std::runtime_error("Invalid number: "+value);
                if(arg=="--frames")options.frames=static_cast<unsigned>(number);
                else if(arg=="--every")options.every=static_cast<unsigned>(number);
                else options.stateInterval=static_cast<unsigned>(number);
            }else throw std::runtime_error("Unknown option: "+arg);
        }
        if(options.assets.empty()||options.source.empty()||options.output.empty())throw std::runtime_error("Required: --assets DIR --source HK3DS --output DIR [--frames N] [--every N] [--fast]");
        if(options.stateInterval&&((!options.replay.empty()&&options.menus)||options.fixedPose))
            throw std::runtime_error("--state-interval requires gameplay without menus or a fixed pose");
        if(options.waitForReplayControl&&(!options.stateInterval||options.save.empty()))
            throw std::runtime_error("--wait-for-replay-control requires --state-interval and --save");
        if(options.replaySpiritFixture&&!options.waitForReplayControl)
            throw std::runtime_error("--replay-spirit-fixture requires --wait-for-replay-control");
        if(!options.replayStart.empty()&&!options.waitForReplayControl)
            throw std::runtime_error("--replay-start requires --wait-for-replay-control");
        if(!options.replayDeltas.empty()&&!options.stateInterval)
            throw std::runtime_error("--replay-unscaled-deltas requires --state-interval");
        if(!options.replayPhase.empty()&&!options.waitForReplayControl)
            throw std::runtime_error("--replay-clock-phase requires --wait-for-replay-control");
        const auto platform=hkpsp::makeHost(options);hkpsp::runGame(*platform,options.frames);return 0;
    }catch(const std::exception& error){std::cerr<<"hkpsp-host: "<<error.what()<<'\n';return 1;}
}
