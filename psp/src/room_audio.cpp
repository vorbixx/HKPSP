#include "room_audio.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace hkpsp {
namespace {
struct Stream {unsigned id;const char* file;const char* source;};
constexpr Stream streams[]={
#define ROOM_AUDIO_STREAM(id,file,source) {id,file,source},
#include "room_audio_streams.inc"
#undef ROOM_AUDIO_STREAM
};
unsigned clip(const char* source){
    if(!source)return ~0u;
    for(const auto& stream:streams)if(!std::strcmp(source,stream.source))return stream.id;
    throw std::runtime_error("Scene audio source needs a PSP stream");
}
bool hasRain(hk3ds::SceneAudioId area){
    using hk3ds::SceneAudioId;
    return area==SceneAudioId::Tutorial||area==SceneAudioId::Dirtmouth||
           area==SceneAudioId::Crossroads||area==SceneAudioId::ShamanTemple;
}
bool hasCaveSurface(hk3ds::SceneAudioId area){return hasRain(area);}
unsigned snapshotRoom(const char* scene){
    if(!scene)return 0;
    if(!std::strcmp(scene,"Crossroads_01"))return 1;
    if(!std::strcmp(scene,"Crossroads_07"))return 7;
    if(!std::strcmp(scene,"Crossroads_33"))return 33;
    if(!std::strcmp(scene,"Crossroads_08"))return 8;
    return 0;
}
struct MixerSnapshot {std::uint32_t id,mixer;float db[8];unsigned char curve[8];};
constexpr MixerSnapshot mixerSnapshots[]={
#define AUDIO_SNAPSHOT(id,mixer,d0,d1,d2,d3,d4,d5,d6,d7,c0,c1,c2,c3,c4,c5,c6,c7) {id,mixer,{d0,d1,d2,d3,d4,d5,d6,d7},{c0,c1,c2,c3,c4,c5,c6,c7}},
#include "audio_snapshots.inc"
#undef AUDIO_SNAPSHOT
};
constexpr std::uint32_t musicMixer=3809,atmosMixer=3805,actorsMixer=3804;
// The area mix's own level per slot (what the hand-made mix already plays): music Normal 3855 Master/Main/Sub at
// 0 dB (the other stems are not raised by the port); atmos winds at 0 dB, rain sources at their -60.4 dB headers.
constexpr float rainHeaderDb=-60.40684127807617f;
float curveAt(unsigned curve,float t){
    // UnityCsReference 2017.4 AudioMixerSnapshotTransitionType: Lerp, Smoothstep, Squared, SquareRoot, BrickwallStart,
    // BrickwallEnd.
    switch(curve){
    case 1:return t*t*(3-2*t);
    case 2:return t*t;
    case 3:return std::sqrt(t);
    case 4:return t>0?1.f:0.f;
    case 5:return t>=1?1.f:0.f;
    default:return t;
    }
}
bool inside(hk3ds::Rect hero,float left,float bottom,float right,float top){
    return hero.left<right&&hero.right>left&&hero.bottom<top&&hero.top>bottom;
}
}
void RoomAudio::FsmLayer::to(const float* to,const unsigned char* curves,unsigned n){
    start=db;for(unsigned i=0;i<8;++i){target[i]=to[i];curve[i]=curves[i];}
    frame=0;frames=n;fresh=true;
    if(!frames)db=target;
}
void RoomAudio::FsmLayer::advance(){
    if(frame>=frames)return;
    const float t=float(++frame)/frames;
    for(unsigned i=0;i<8;++i)db[i]=start[i]+(target[i]-start[i])*curveAt(curve[i],t);
}
float RoomAudio::FsmLayer::gain(unsigned slot) const{
    // -80 dB is Unity's floor: silent.
    return db[slot]<=-79.9f?0.f:std::pow(10.f,db[slot]/20.f);
}
// Normal 3855 on the music mixer (audio_snapshots.inc): Master/Main/Sub 0 dB, Main Alt/Action/Tension/Extra -60 dB.
constexpr float musicNormalDb[7]={0,0,0,-60,-60,-60,-60};
// MusicChannels (Main, MainAlt, Action, Sub, Tension, Extra) -> music mixer group slot.
constexpr unsigned cueGroup[audioCueChannels]={1,3,4,2,5,6};
// The area cues the port plays by hand: their MusicCue objects (sceneAudioProfile comments), so an FSM cue equal to
// the area's own cue changes nothing (ApplyMusicCue ignores the current cue).
bool areaCue(hk3ds::SceneAudioId area,const char* asset,std::uint32_t path){
    using hk3ds::SceneAudioId;
    if(area==SceneAudioId::Crossroads)return path==86&&!std::strcmp(asset,"sharedassets19.assets");
    if(area==SceneAudioId::Greenpath||area==SceneAudioId::GreenpathSub)return path==27&&!std::strcmp(asset,"sharedassets36.assets");
    return false;
}
bool RoomAudio::fsmSnapshot(std::uint32_t pathId,float seconds){
    for(const auto& s:mixerSnapshots){
        if(s.id!=pathId)continue;
        const unsigned frames=std::isfinite(seconds)&&seconds>0?unsigned(std::lround(std::min(seconds,600.f)*30)):0u;
        float rel[8]{};
        if(s.mixer==musicMixer){
            rel[0]=s.db[0];rel[1]=s.db[1];rel[2]=s.db[2];music_.to(rel,s.curve,frames);
            float all[8]{};for(unsigned i=0;i<7;++i)all[i]=s.db[i]-musicNormalDb[i];
            musicGroups_.to(all,s.curve,frames);
        }
        else if(s.mixer==atmosMixer){
            for(unsigned i=0;i<5;++i)rel[i]=s.db[i];
            rel[5]=s.db[5]-rainHeaderDb;rel[6]=s.db[6]-rainHeaderDb;rel[7]=s.db[7];
            atmos_.to(rel,s.curve,frames);
        }else if(s.mixer==actorsMixer){rel[0]=s.db[0];actors_.to(rel,s.curve,frames);}
        // EnviroEffects, Music Effects, Shade and the option mixers have no PSP voices (no reverb/effect buses).
        return true;
    }
    return false;
}
void RoomAudio::updateAtmosphere(AudioDevice& device,hk3ds::SceneAudioId area,unsigned epoch,unsigned room,bool caveMuted){
    // Stable original source identities permit both cues to overlap. One
    // streaming cursor per clip; none are duplicated in the shared slots.
    constexpr unsigned voices[]={hk3ds::windFirstChannel,audioCaveNoisesVoice,
                                 audioSurfaceWindVoice,audioSurfaceGateVoice};
    constexpr unsigned clips[]={240,241,242,243};
    const bool surface=atmosArea_==hk3ds::SceneAudioId::Dirtmouth;
    // 3DS Silent cue (wind_audio Silent profile: no sources) mutes the Cave wind too.
    // The mute reuses this 0.5 s overlap ramp; the Cave voices stop when it completes.
    const auto target=[&](unsigned i){return i<2?(surface||atmosMuted_?-80.f:0.f):
        (surface?(i==2?0.f:-2.2889833450317383f):-80.f);};
    if(atmosFrame_<15){
        const float t=float(++atmosFrame_)/15;
        for(unsigned i=0;i<4;++i){
            // at Cave3852: Cave sqrt / Surface smoothstep. at Surface3890:
            // Cave linear / Surface sqrt. Same dB convention as music.
            const float curve=(i<2?!surface:surface)?std::sqrt(t):
                (i<2?t:t*t*(3-2*t));
            atmosDb_[i]=atmosStartDb_[i]+(target(i)-atmosStartDb_[i])*curve;
        }
    }
    if(!hasCaveSurface(area)){
        if(hasCaveSurface(atmosArea_))for(unsigned voice:voices)device.stop(voice);
        atmosArea_=area;return;
    }
    if(area!=atmosArea_||epoch!=atmosEpoch_||room!=atmosRoom_||caveMuted!=atmosMuted_){
        atmosStartDb_=atmosDb_;atmosFrame_=0;
        atmosArea_=area;atmosEpoch_=epoch;atmosRoom_=room;atmosMuted_=caveMuted;
    }
    const bool incomingSurface=area==hk3ds::SceneAudioId::Dirtmouth;
    for(unsigned i=0;i<4;++i){
        // Muted Cave voices keep playing through the ramp, then stop like other disabled sources.
        const bool enabled=(i>=2)==incomingSurface&&(i>=2||!caveMuted);
        if(!enabled&&atmosFrame_==15){
            if(device.active(voices[i]))device.stop(voices[i]);
            continue;
        }
        // Slots 1-4: Cave Wind, Cave Noises, Surface Wind 1, Surface Wind 2 (clips 240-243), under the FSM layer.
        const float gain=std::pow(10.f,atmosDb_[i]/20.f)*atmos_.gain(0)*atmos_.gain(1+i);
        if(device.active(voices[i]))device.volumePan(voices[i],gain,0);
        else if(enabled)device.play(voices[i],clips[i],true,gain);
    }
}
void RoomAudio::transitionMusicSnapshot(Snapshot snapshot,unsigned frames){
    snapshotStartDb_=musicDb_;snapshotFrame_=0;snapshotFrames_=frames;
    snapshot_=snapshot;
}
void RoomAudio::advanceMusicSnapshot(){
    if(snapshotFrame_<snapshotFrames_){
        const float t=float(++snapshotFrame_)/snapshotFrames_;
        // resources.assets mixer3809: Normal3855 / Sub Area3865 / Silent3896.
        // Unity 2017.4 curves: 2=Squared, 3=SquareRoot. Main is bass;
        // Sub is melody. Interpolate mixer dB, then convert to source gain.
        const bool silent=snapshot_==Snapshot::Silent,subArea=snapshot_==Snapshot::SubArea;
        const float subCurve=silent?t*t:std::sqrt(t);
        const float mainCurve=subArea?t*t:subCurve;
        const float mainTarget=silent?-60.f:subArea?-59.60676193237305f:0.f;
        const float subTarget=silent?-60.f:subArea?.025578511878848076f:0.f;
        musicDb_[0]=snapshotStartDb_[0]+(mainTarget-snapshotStartDb_[0])*mainCurve;
        musicDb_[1]=snapshotStartDb_[1]+(subTarget-snapshotStartDb_[1])*subCurve;
    }
    // Waiting to apply a snapshot does not freeze the previous mixer fade.
    if(snapshotDelayFrames_&&!--snapshotDelayFrames_)transitionMusicSnapshot(Snapshot::Normal,150);
}
void RoomAudio::requestMusic(hk3ds::SceneAudioId cue,unsigned delay){
    if(requestedMusic_==cue)return;
    requestedMusic_=cue;musicDelayFrames_=delay;musicPending_=true;
}
void RoomAudio::updateMusic(AudioDevice& device){
    using namespace hk3ds;
    if(fsmCue_>=0||cueStage_)return;  // an FSM cue owns the music sources
    const bool replace=musicPending_&&!musicDelayFrames_;
    const auto oldMask=sceneAudioProfile(activeMusic_).musicMask;
    if(replace){activeMusic_=requestedMusic_;musicPending_=false;}
    if(musicDelayFrames_)--musicDelayFrames_;
    const auto& profile=sceneAudioProfile(sceneAudioKeepsPhase(activeMusic_,area_)?area_:activeMusic_);
    for(unsigned index=0;index<profile.files.size();++index){
        const unsigned voice=windFirstChannel+index;
        if(!(profile.musicMask&(1u<<index))){if(replace&&(oldMask&(1u<<index)))device.stop(voice);continue;}
        // Greenpath plays Main (bass) and Sub (melody) as separate streams too, at the scene snapshot's levels.
        const bool crossroads=activeMusic_==SceneAudioId::Crossroads||activeMusic_==SceneAudioId::Greenpath||
                              activeMusic_==SceneAudioId::GreenpathSub;
        const bool dirtmouth=activeMusic_==SceneAudioId::Dirtmouth;
        // FSM layer: Crossroads plays Main (1) and Sub (2) as separate streams, Dirtmouth Main only; other areas mix
        // their stems into one stream, which follows the louder of Main and Sub.
        const float layer=music_.gain(0)*(crossroads&&index==1?music_.gain(1):crossroads&&index==2?music_.gain(2):
            dirtmouth?music_.gain(1):std::max(music_.gain(1),music_.gain(2)));
        const float gain=layer*(crossroads||dirtmouth?std::pow(10.f,musicDb_[crossroads?index-1:0]/20.f):profile.gains[index]);
        if(replace||!device.active(voice))device.play(voice,clip(profile.files[index]),true,gain);
        else device.volumePan(voice,gain,0);
    }
    // Action is phase-locked to Main by equal loop length and pitch;
    // Tension loops independently. Both carry fixed -60 dB in the headers.
    for(const auto voice:{audioTensionVoice,audioActionVoice}){
        if(activeMusic_==SceneAudioId::Crossroads){
            // Their -60 dB stays in the clip headers; only the music Master of an FSM snapshot moves them.
            if(replace||!device.active(voice))device.play(voice,voice==audioTensionVoice?247:250,true,music_.gain(0));
            else device.volumePan(voice,music_.gain(0),0);
        }else if(device.active(voice))device.stop(voice);
    }
}
float RoomAudio::cueGain(unsigned channel)const{
    // AudioManager plays every enabled channel at volume 1; the mixer's Master and the channel's group set the level.
    const float master=musicNormalDb[0]+musicGroups_.db[0],group=musicNormalDb[cueGroup[channel]]+musicGroups_.db[cueGroup[channel]];
    return master<=-79.9f||group<=-79.9f?0.f:std::pow(10.f,(master+group)/20.f);
}
bool RoomAudio::fsmMusicCue(const char* asset,std::uint32_t pathId,float delay,float transition){
    (void)transition;  // stopping the disabled channels after it: every music source already stopped at the start
    int index=-1;
    for(unsigned i=0;i<cues_.size();++i)if(cues_[i].path==pathId&&!std::strcmp(cues_[i].asset,asset))index=int(i);
    if(index<0)return false;
    // ApplyMusicCue: the cue already current changes nothing (the FSM cue, or the area's own cue when none plays).
    const int current=pendingCue_>=0?pendingCue_:fsmCue_;
    if(current==index||(current<0&&areaCue(area_,asset,pathId)))return true;
    pendingCue_=index;cueStage_=1;
    // WaitForSecondsRealtime(delayTime): 30 frames a second.
    cueDelayFrames_=std::isfinite(delay)&&delay>0?unsigned(std::lround(std::min(delay,60.f)*30)):0u;
    return true;
}
unsigned RoomAudio::cueStreams() const{
    if(fsmCue_<0)return 0;
    unsigned n=0;
    for(const auto s:cues_[unsigned(fsmCue_)].stem)n+=s!=0xffff;
    return n>cueFreed_?n-cueFreed_:0u;
}
void RoomAudio::stopAreaMusic(AudioDevice& device){
    const auto& profile=hk3ds::sceneAudioProfile(activeMusic_);
    const auto stop=[&](unsigned voice){if(device.active(voice))++cueFreed_;device.stop(voice);};
    for(unsigned i=0;i<profile.files.size();++i)if(profile.musicMask&(1u<<i))stop(hk3ds::windFirstChannel+i);
    for(const auto voice:{audioTensionVoice,audioActionVoice})stop(voice);
}
void RoomAudio::skipCue(AudioDevice& device){
    for(unsigned c=0;c<audioCueChannels;++c)device.stop(audioCueVoice+c);
    fsmCue_=pendingCue_=-1;cueStage_=0;cueFreed_=0;cueDrop_=3;++cueSkips_;
}
void RoomAudio::updateCue(AudioDevice& device){
    // Three frames after a cue ended, its slots' prefixes go (no idle cue memory).
    if(cueDrop_&&fsmCue_<0&&!cueStage_&&!--cueDrop_)device.dropCueStreams();
    if(cueStage_==1){
        if(cueDelayFrames_){--cueDelayFrames_;return;}
        // Stop all six music sources (the area's music voices and the previous cue's), then open the new stems.
        stopAreaMusic(device);
        for(unsigned c=0;c<audioCueChannels;++c)device.stop(audioCueVoice+c);
        fsmCue_=pendingCue_;pendingCue_=-1;cueStage_=2;cueReady_.fill(false);
        // A stopped stream hands its ring back once idle for idleMicros (50 ms, audio_file_stream.inc); 8 frames measured
        // with no underrun in Crossroads_04 (HKDecline over the area atmosphere).
        cueSettle_=8u;  // also lets the rings this cue adds be allocated (streamRings runs before the room update)
    }
    if(fsmCue_<0)return;
    const auto& cue=cues_[unsigned(fsmCue_)];
    if(cueStage_==2){
        bool all=true;
        for(unsigned c=0;c<audioCueChannels;++c){
            if(cue.stem[c]==0xffff||cueReady_[c])continue;
            const int r=device.reloadCueStream(c,cueStems_[cue.stem[c]]);
            // No memory for the slot (bug 28): skip the cue, the area keeps the music; never throw mid-room.
            if(r<0){skipCue(device);return;}
            cueReady_[c]=r>0;
            all=all&&cueReady_[c];
        }
        if(!all)return;
        if(cueSettle_){--cueSettle_;device.releaseIdleStreams();return;}
        // Its rings could not all be allocated: skip it rather than leave the room with silent music.
        if(device.streamRingsMissing()){skipCue(device);return;}
        // Every enabled channel starts in the same packet: the stems stay in phase (MusicChannelSync).
        for(unsigned c=0;c<audioCueChannels;++c)
            if(cue.stem[c]!=0xffff)device.play(audioCueVoice+c,audioCueClip+c,true,cueGain(c));
        cueStage_=0;return;
    }
    for(unsigned c=0;c<audioCueChannels;++c)
        if(cue.stem[c]!=0xffff&&device.active(audioCueVoice+c))device.volumePan(audioCueVoice+c,cueGain(c),0);
}
const RoomAudio::SceneMusic* RoomAudio::sceneMusic(const char* scene) const{
    if(scene)for(const auto& m:sceneMusic_)if(!std::strcmp(m.name,scene))return &m;
    return nullptr;
}
hk3ds::SceneAudioId RoomAudio::area(const char* scene) const{
    using hk3ds::SceneAudioId;
    const auto id=hk3ds::sceneAudioId(scene);
    if(id!=SceneAudioId::Silent)return id;
    // SceneManager musicCue sharedassets36:27 and atmosCue sharedassets128:174: the Greenpath profile's own cues.
    const auto* own=sceneMusic(scene);
    if(own&&own->cue>=0&&areaCue(SceneAudioId::Greenpath,cues_[unsigned(own->cue)].asset,cues_[unsigned(own->cue)].path)&&
       own->atmos==174&&!std::strcmp(own->atmosAsset,"sharedassets128.assets"))return SceneAudioId::Greenpath;
    return id;
}
void RoomAudio::loadCues(Platform& platform,AudioDevice& device){
    // rooms/music-cues/music-cues.bin: 'HMC1', version 2 or 3, cue count, stem count; per stem a 32s data path; per cue
    // 48s asset, u32 path id, 6 x (u16 stem, u8 sync, pad), u32 alternative count (0 in every shipped cue); version 3
    // then u32 scene count and per scene 40s name, u32 cue index (0xffffffff none), u32 music snapshot path id, f32
    // musicTransitionTime, u32 atmosCue path id, 24s atmosCue asset (tools/psp/export_music_cues.py). No table: FSM cues
    // are misses, no scene music.
    const auto table=platform.path("rooms/music-cues/music-cues.bin");
    FILE* f=std::fopen(table.c_str(),"rb");
    if(!f)return;
    unsigned char head[16]{};
    bool ok=std::fread(head,1,16,f)==16&&!std::memcmp(head,"HMC1",4);
    unsigned version=0,count=0,stems=0;
    if(ok){std::memcpy(&version,head+4,4);std::memcpy(&count,head+8,4);std::memcpy(&stems,head+12,4);}
    ok=ok&&(version==2||version==3)&&count<=64&&stems>0&&stems<=256;
    for(unsigned i=0;ok&&i<stems;++i){
        char name[32]{};ok=std::fread(name,1,32,f)==32&&std::memchr(name,0,32);
        if(ok)cueStems_.push_back(platform.path(name));
    }
    for(unsigned i=0;ok&&i<count;++i){
        Cue c{};unsigned char rec[52+4*audioCueChannels+4]{};
        ok=std::fread(rec,1,sizeof rec,f)==sizeof rec&&std::memchr(rec,0,48);
        if(!ok)break;
        std::memcpy(c.asset,rec,48);std::memcpy(&c.path,rec+48,4);
        for(unsigned k=0;k<audioCueChannels;++k){std::uint16_t s;std::memcpy(&s,rec+52+4*k,2);c.stem[k]=s;ok=ok&&(s==0xffff||s<stems);}
        unsigned alts=0;std::memcpy(&alts,rec+52+4*audioCueChannels,4);
        ok=ok&&alts==0;  // PlayerData alternatives would need the save here; none is shipped
        cues_.push_back(c);
    }
    unsigned scenes=0;
    if(ok&&version==3)ok=std::fread(&scenes,4,1,f)==1&&scenes<=512;
    for(unsigned i=0;ok&&i<scenes;++i){
        unsigned char rec[80]{};SceneMusic m{};
        ok=std::fread(rec,1,sizeof rec,f)==sizeof rec&&std::memchr(rec,0,40)&&std::memchr(rec+56,0,24);
        if(!ok)break;
        std::memcpy(m.name,rec,40);std::uint32_t cue=0;std::memcpy(&cue,rec+40,4);
        std::memcpy(&m.snapshot,rec+44,4);std::memcpy(&m.transition,rec+48,4);
        std::memcpy(&m.atmos,rec+52,4);std::memcpy(m.atmosAsset,rec+56,24);
        ok=(cue==0xffffffffu||cue<cues_.size())&&std::isfinite(m.transition);
        m.cue=cue==0xffffffffu?-1:int(cue);
        sceneMusic_.push_back(m);
    }
    ok=ok&&std::fgetc(f)==EOF;std::fclose(f);
    if(!ok)throw std::runtime_error("Music cue table: "+table);
    // Six stream slots on the bank's first stem (admitting the bank, lazy: no prefix memory until a cue binds them); a
    // cue reopens them on any admitted file: the bank or an area stream (reloadCueStream).
    for(unsigned c=0;c<audioCueChannels;++c){
        device.load(audioCueClip+c,platform.path("rooms/music-cues/f0.pcm"),true);device.musicClip(audioCueClip+c);
    }
}
void RoomAudio::load(Platform& platform,AudioDevice& device){
    platform_=&platform;
    regionScene_.clear();
    regions_.clear();
    loadCues(platform,device);
    for(const auto& stream:streams){
        device.load(stream.id,platform.path(stream.file),true);
        if(std::strncmp(stream.source,"music-",6)==0)device.musicClip(stream.id);
    }
}
void RoomAudio::loadRegions(const char* scene){
    if(!platform_||!scene)return;
    if(regionScene_==scene)return;
    regionScene_=scene;
    regions_.clear();
    const auto path=platform_->path(std::string("scenes/")+scene+"/room-regions.bin");
    FILE* file=std::fopen(path.c_str(),"rb");
    if(!file)return;
    unsigned char header[8]{};unsigned count=0;
    bool ok=std::fread(header,1,8,file)==8&&!std::memcmp(header,"HRG1",4);
    if(ok)std::memcpy(&count,header+4,4);
    ok=ok&&count<=4096;
    for(unsigned i=0;ok&&i<count;++i){
        unsigned char data[48]{};
        if(std::fread(data,1,sizeof(data),file)!=sizeof(data)){ok=false;break;}
        AudioRegion region{};
        std::memcpy(&region.left,data+0,4);std::memcpy(&region.bottom,data+4,4);
        std::memcpy(&region.right,data+8,4);std::memcpy(&region.top,data+12,4);
        std::memcpy(&region.kind,data+16,4);std::memcpy(&region.environment,data+20,4);
        std::memcpy(&region.enterSnapshot,data+24,4);std::memcpy(&region.exitSnapshot,data+28,4);
        std::memcpy(&region.enterCue,data+32,4);std::memcpy(&region.exitCue,data+36,4);
        std::memcpy(&region.enterTransition,data+40,4);std::memcpy(&region.exitTransition,data+44,4);
        if(region.kind<1||region.kind>2||!std::isfinite(region.left)||!std::isfinite(region.bottom)||
           !std::isfinite(region.right)||!std::isfinite(region.top)||region.left>=region.right||region.bottom>=region.top||
           !std::isfinite(region.enterTransition)||!std::isfinite(region.exitTransition)){
            ok=false;break;
        }
        regions_.push_back(region);
    }
    std::fclose(file);
    if(!ok)regions_.clear();
}
unsigned RoomAudio::environment(const char* scene,hk3ds::Rect hero){
    loadRegions(scene);
    for(const auto& region:regions_)
        if(region.kind==1&&inside(hero,region.left,region.bottom,region.right,region.top))return region.environment;
    return ~0u;
}
void RoomAudio::update(AudioDevice& device,const char* scene,unsigned epoch,const char* /*destination*/,hk3ds::Rect hero,
                       FightAudio fight){
    using namespace hk3ds;
    const auto area=this->area(scene);
    const auto& profile=sceneAudioProfile(area);
    std::array<unsigned,WindCue::ChannelCount> clips{};
    // Reject an unsupported source before issuing any partial scene commands.
    for(unsigned i=0;i<clips.size();++i)clips[i]=clip(profile.files[i]);
    advanceMusicSnapshot();
    if(epoch!=layerEpoch_){
        layerEpoch_=epoch;
        for(auto* l:{&music_,&atmos_,&actors_,&musicGroups_})if(!l->fresh)l->reset();
    }
    for(auto* l:{&music_,&atmos_,&actors_,&musicGroups_}){l->advance();l->fresh=false;}
    if(epoch!=cueEpoch_){
        // A new scene: its SceneManager applies the scene's own cue, which replaces an FSM cue (and a pending one).
        // Areas without a hand-made profile take it from the table: the music snapshot (TransitionTo over
        // musicTransitionTime) and ApplyMusicCue, which keeps a cue already playing (Waterways room to room).
        const SceneMusic* own=area==SceneAudioId::Silent?sceneMusic(scene):nullptr;
        if(own&&own->cue>=0){
            if(own->snapshot)fsmSnapshot(own->snapshot,own->transition);
            const int current=pendingCue_>=0?pendingCue_:fsmCue_;
            if(current!=own->cue){pendingCue_=own->cue;cueStage_=1;cueDelayFrames_=0;}
        }else if(cueEpoch_!=~0u&&(fsmCue_>=0||cueStage_)){
            for(unsigned c=0;c<audioCueChannels;++c)device.stop(audioCueVoice+c);
            fsmCue_=pendingCue_=-1;cueStage_=0;cueFreed_=0;cueDrop_=3;requestedMusic_=SceneAudioId::Silent;
        }
        cueEpoch_=epoch;
    }
    const auto room=snapshotRoom(scene);
    for(auto& region:regions_){
        if(region.kind!=2)continue;
        const bool active=inside(hero,region.left,region.bottom,region.right,region.top);
        if(active==region.inside)continue;
        const auto path=active?region.enterSnapshot:region.exitSnapshot;
        const auto seconds=active?region.enterTransition:region.exitTransition;
        if(path)fsmSnapshot(path,seconds);
        if(region.enterCue||region.exitCue)requestMusic(area,0);
        region.inside=active;
    }
    const bool entered=area!=area_||room!=snapshotRoom_||epoch!=snapshotEpoch_;
    if(room&&entered){
        // SceneManager reapplies snapshots on entry even when the MusicCue
        // is unchanged. Its pending wait is independent of the cue's wait.
        snapshotDelayFrames_=room==1?30u:0u;
        if(!snapshotDelayFrames_)transitionMusicSnapshot(room==33?Snapshot::SubArea:Snapshot::Normal,
                                                         room==33?180u:60u);
        requestMusic(area,room==1?30u:0u);
    }else if(area==SceneAudioId::Tutorial&&entered){
        snapshotDelayFrames_=0;
        transitionMusicSnapshot(Snapshot::Silent,60);
    }else if(area==SceneAudioId::Dirtmouth){
        // Dirtmouth's authored MusicRegion is handled by the generic region table above.
    }else if(entered){
        if(!sceneAudioKeepsPhase(requestedMusic_,area))requestMusic(area,0);
        if(area==SceneAudioId::Crossroads||area==SceneAudioId::Greenpath||area==SceneAudioId::GreenpathSub){
            // SceneManager: the scene's music snapshot, TransitionTo(musicTransitionTime) (cue table version 3).
            // Normal 3855, Sub Area 3865 (melody only), Silent 3896; a scene without a table entry: Normal at once.
            snapshotDelayFrames_=0;
            const auto* own=sceneMusic(scene);
            const std::uint32_t id=own?own->snapshot:0u;
            const unsigned frames=own?unsigned(std::lround(std::max(0.f,std::min(own->transition,60.f))*30)):0u;
            if(id==3865u||id==3896u||(id==3855u&&frames))
                transitionMusicSnapshot(id==3865u?Snapshot::SubArea:id==3896u?Snapshot::Silent:Snapshot::Normal,std::max(frames,1u));
            else{musicDb_={};snapshotFrame_=snapshotFrames_=0;}
        }
    }
    // The fight owns the music cue while active; Defeated silences it until the
    // room changes. Dormant keeps the area cue (the 3DS rule's default branch).
    if(fight==FightAudio::FalseKnight)requestMusic(SceneAudioId::FalseKnight,0);
    else if(fight==FightAudio::Defeated)requestMusic(SceneAudioId::Silent,0);
    snapshotRoom_=room;snapshotEpoch_=epoch;
    area_=area;
    // Ordinary departures have no AudioManager calls. Apply the next cue
    // only when its SceneManager starts, independently of the screen fade.
    // Account for time since the previous command before starting a new fade.
    // The scene's first packet is at t=0, not one frame into the envelope.
    cue_.advance(1.f/30);cue_.scene(epoch,true,area);
    for(unsigned i=0;i<playing_.size();++i){
        const auto& channel=cue_.channels()[i];const auto voice=windFirstChannel+i;
        if(hasCaveSurface(area)||(profile.musicMask&(1u<<i))){
            if(playing_[i]!=~0u){device.stop(voice);playing_[i]=~0u;}
            continue;
        }
        if(channel.playing){
            // Outside Cave / Surface the area atmosphere is one stream: the FSM layer's loudest other area group.
            const float gain=channel.gain*profile.gains[i]*atmos_.gain(0)*atmos_.gain(7);
            if(playing_[i]!=clips[i]||!device.active(voice))
                device.play(voice,clips[i],true,gain);
            else device.volumePan(voice,gain,0);
            playing_[i]=clips[i];
        }else if(playing_[i]!=~0u){device.stop(voice);playing_[i]=~0u;}
    }
    updateCue(device);
    updateMusic(device);
    updateAtmosphere(device,area,epoch,room,fight==FightAudio::Defeated);
    // Cave and Surface enable sources 5/6, both at -60.40684127807617 dB.
    // Gain lives in each clip header. Keep their independent phase even when
    // the music cue changes (Tutorial -> Town -> Crossroads); no file I/O here.
    // Use one stable cue identity because both rain sources remain enabled.
    const bool rain=hasRain(area);
    for(unsigned i=0;i<2;++i){
        const unsigned voice=audioRainIndoorVoice+i;
        if(rain){
            const float gain=atmos_.gain(0)*atmos_.gain(5+i);
            if(!device.active(voice))device.play(voice,248+i,true,gain);
            else device.volumePan(voice,gain,0);
        }else if(device.active(voice))device.stop(voice);
    }
}
}
