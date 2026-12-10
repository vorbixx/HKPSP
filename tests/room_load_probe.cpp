// Release gate: load every scene folder of a player package with the same loaders the PSP room switch uses
// (scene.bin, tutorial-room.bin with its lever / motion / shroom side files). One failing room stops play on the
// console ("Failed asset"); this lists them all at once (user 2026-12-11: Crossroads_06 failed after the temple).
// Usage: room_load_probe <package data dir>   exit 1 if any room fails.
#include <cstdio>
#include <filesystem>
#include <string>
#include "../include/scene.hpp"
#include "../include/terrain.hpp"

int main(int argc,char** argv){
    if(argc<2){std::fprintf(stderr,"usage: room_load_probe <data dir>\n");return 2;}
    namespace fs=std::filesystem;
    unsigned rooms=0,failed=0;
    for(const auto& entry:fs::directory_iterator(fs::path(argv[1])/"scenes")){
        if(!entry.is_directory())continue;
        const auto dir=entry.path();
        if(!fs::exists(dir/"tutorial-room.bin"))continue;
        ++rooms;
        hk3ds::SceneBank scene;hk3ds::TerrainBank terrain;
        const bool sceneOk=!fs::exists(dir/"scene.bin")||scene.load((dir/"scene.bin").string().c_str());
        const bool terrainOk=terrain.load((dir/"tutorial-room.bin").string().c_str());
        if(!sceneOk||!terrainOk){
            ++failed;std::printf("FAIL %s%s%s\n",dir.filename().string().c_str(),sceneOk?"":" scene.bin",terrainOk?"":" tutorial-room.bin");
        }
    }
    std::printf("%u rooms, %u failed\n",rooms,failed);
    return failed?1:0;
}
