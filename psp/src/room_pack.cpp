// Kept empty in the PC build, like the PSP backend.
#ifdef __PSP__
#include "room_pack.hpp"
#include <pspkernel.h>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

extern "C" std::FILE* __real_fopen(const char* path,const char* mode);
extern "C" std::FILE* fmemopen(void* memory,std::size_t size,const char* mode);  // newlib hides it from strict C++17

namespace hkpsp::room_pack {
bool headsOnly=false;
namespace {
// "HRP1", count, then count entries {path offset, data offset, size, kind}; offsets from the file's start,
// paths relative to the data folder and zero-terminated.
struct Entry {std::uint32_t path,data,size,kind;};
enum Kind:std::uint32_t {File=0,Head=1,OnCard=2};
std::vector<unsigned char> bytes;
std::string root,ownScene,ownRoom;
int owner=-1;
std::uint32_t count=0;
Entry entry(std::uint32_t i){Entry e;std::memcpy(&e,bytes.data()+8+i*sizeof e,sizeof e);return e;}
bool valid(){
    if(bytes.size()<8||std::memcmp(bytes.data(),"HRP1",4)||bytes.back())return false;
    std::memcpy(&count,bytes.data()+4,4);
    if(count>4096||8+count*sizeof(Entry)>bytes.size())return false;
    for(std::uint32_t i=0;i<count;++i){
        const auto e=entry(i);
        if(e.path>=bytes.size()||e.kind>OnCard||(e.kind!=OnCard&&(!e.size||e.data>bytes.size()||e.size>bytes.size()-e.data)))return false;
    }
    return true;
}
}
void open(const std::string& sceneRoot,const char* scene){
    close();
    const std::string path=sceneRoot+"/scenes/"+scene+"/room.pack";
    std::unique_ptr<std::FILE,decltype(&std::fclose)> file(__real_fopen(path.c_str(),"rb"),&std::fclose);
    if(!file)return;
    unsigned char chunk[4096];
    for(std::size_t got;(got=std::fread(chunk,1,sizeof chunk,file.get()))>0;)bytes.insert(bytes.end(),chunk,chunk+got);
    if(std::ferror(file.get())||!valid()){close();return;}
    root=sceneRoot+"/";ownScene=std::string("scenes/")+scene+"/";ownRoom=std::string("rooms/")+scene+"/";
    owner=sceKernelGetThreadId();
}
void close(){owner=-1;count=0;std::vector<unsigned char>().swap(bytes);}
std::FILE* find(const char* path,const char* mode,bool& known){
    known=false;
    if(owner<0||mode[0]!='r'||std::strchr(mode,'+')||owner!=sceKernelGetThreadId()||std::strncmp(path,root.c_str(),root.size()))return nullptr;
    const char* name=path+root.size();while(*name=='/')++name;
    for(std::uint32_t i=0;i<count;++i){
        const auto e=entry(i);
        if(std::strcmp(reinterpret_cast<const char*>(bytes.data()+e.path),name))continue;
        if(e.kind==OnCard||(e.kind==Head&&!headsOnly))return nullptr;
        std::FILE* file=fmemopen(bytes.data()+e.data,e.size,"rb");
        known=file!=nullptr;return file;
    }
    if(!std::strncmp(name,ownScene.c_str(),ownScene.size())||!std::strncmp(name,ownRoom.c_str(),ownRoom.size())){
        known=true;errno=ENOENT;
    }
    return nullptr;
}
}
extern "C" std::FILE* __wrap_fopen(const char* path,const char* mode){
    bool known=false;
    auto* file=hkpsp::room_pack::find(path,mode,known);
    return known?file:__real_fopen(path,mode);
}
#endif
