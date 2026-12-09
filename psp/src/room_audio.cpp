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
bool inTownMusicRegion(hk3ds::Rect hero){
    constexpr float x=130.99813842773438f,y=22.13051986694336f;
    constexpr float halfWidth=70.80499267578125f/2,halfHeight=32.49988555908203f/2;
    return hero.left<x+halfWidth&&hero.right>x-halfWidth&&
           hero.bottom<y+halfHeight&&hero.top>y-halfHeight;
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
bool RoomAudio::fsmSnapshot(std::uint32_t pathId,float seconds){
    for(const auto& s:mixerSnapshots){
        if(s.id!=pathId)continue;
        const unsigned frames=std::isfinite(seconds)&&seconds>0?unsigned(std::lround(std::min(seconds,600.f)*30)):0u;
        float rel[8]{};
        if(s.mixer==musicMixer){rel[0]=s.db[0];rel[1]=s.db[1];rel[2]=s.db[2];music_.to(rel,s.curve,frames);}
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
    const bool replace=musicPending_&&!musicDelayFrames_;
    const auto oldMask=sceneAudioProfile(activeMusic_).musicMask;
    if(replace){activeMusic_=requestedMusic_;musicPending_=false;}
    if(musicDelayFrames_)--musicDelayFrames_;
    const auto& profile=sceneAudioProfile(sceneAudioKeepsPhase(activeMusic_,area_)?area_:activeMusic_);
    for(unsigned index=0;index<profile.files.size();++index){
        const unsigned voice=windFirstChannel+index;
        if(!(profile.musicMask&(1u<<index))){if(replace&&(oldMask&(1u<<index)))device.stop(voice);continue;}
        const bool crossroads=activeMusic_==SceneAudioId::Crossroads;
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
void RoomAudio::load(Platform& platform,AudioDevice& device){
    for(const auto& stream:streams){
        device.load(stream.id,platform.path(stream.file),true);
        if(std::strncmp(stream.source,"music-",6)==0)device.musicClip(stream.id);
    }
}
void RoomAudio::update(AudioDevice& device,const char* scene,unsigned epoch,const char* /*destination*/,hk3ds::Rect hero,
                       FightAudio fight){
    using namespace hk3ds;
    const auto area=sceneAudioId(scene);
    const auto& profile=sceneAudioProfile(area);
    std::array<unsigned,WindCue::ChannelCount> clips{};
    // Reject an unsupported source before issuing any partial scene commands.
    for(unsigned i=0;i<clips.size();++i)clips[i]=clip(profile.files[i]);
    advanceMusicSnapshot();
    if(epoch!=layerEpoch_){
        layerEpoch_=epoch;
        for(auto* l:{&music_,&atmos_,&actors_})if(!l->fresh)l->reset();
    }
    for(auto* l:{&music_,&atmos_,&actors_}){l->advance();l->fresh=false;}
    const auto room=snapshotRoom(scene);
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
        // level7:4080 calls TransitionTo directly, not the SceneManager's
        // delayed snapshot API; its enter and exit share cue s7:639 (Main).
        if(entered)inTownMusicRegion_=false;
        const bool inside=inTownMusicRegion(hero);
        if(inside!=inTownMusicRegion_){
            transitionMusicSnapshot(inside?Snapshot::Normal:Snapshot::Silent,
                                    inside?(requestedMusic_==area?90u:30u):180u);
            requestMusic(area,0);
            inTownMusicRegion_=inside;
        }
    }else if(entered){
        if(!sceneAudioKeepsPhase(requestedMusic_,area))requestMusic(area,0);
        if(area==SceneAudioId::Crossroads){
            snapshotDelayFrames_=0;musicDb_={};snapshotFrame_=snapshotFrames_=0;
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
