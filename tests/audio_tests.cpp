#include "audio.hpp"
#include "world_transport_audio.hpp"
#include "world_city_crest_audio.hpp"
#include "world_stag_audio.hpp"
#include "world_shaman_audio.hpp"
#include "shade.hpp"
#include "wind_audio.hpp"
#include "audio_channels.hpp"
#include "hero_tuning.hpp"
#include "great_door.hpp"
#include "terrain.hpp"
#include "room_entities.hpp"
#include "conditional_events.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <limits>
using namespace hk3ds;
namespace {
unsigned assertions=0;
void check(bool ok,const char* message){++assertions;if(!ok){std::fprintf(stderr,"FAIL %s\n",message);std::exit(1);}}
void put(std::vector<unsigned char>& b,unsigned offset,unsigned value,unsigned count){for(unsigned i=0;i<count;++i)b[offset+i]=(value>>(i*8))&255;}
void write(const char* path,const std::vector<unsigned char>& bytes){auto* f=std::fopen(path,"wb");check(f!=nullptr,"WAV fixture opens");check(std::fwrite(bytes.data(),1,bytes.size(),f)==bytes.size(),"WAV fixture writes");std::fclose(f);}
unsigned windReadFaults=0,windSeekFaults=0,windReads=0,windSeeks=0,windDirtySeeks=0;
int windErrno=EIO;
bool windEof=false;
std::size_t windRead(void* destination,std::size_t size,std::size_t count,FILE* file)
{
    ++windReads;
    if(!windReadFaults)return std::fread(destination,size,count,file);
    --windReadFaults;
    if(windEof){std::fseek(file,0,SEEK_END);return std::fread(destination,size,count,file);}
    const auto received=std::fread(destination,size,std::min<std::size_t>(3,count),file);
    errno=windErrno;return received;
}
int windSeek(FILE* file,long offset,int whence)
{
    ++windSeeks;if(std::ferror(file)||std::feof(file))++windDirtySeeks;
    if(windSeekFaults){--windSeekFaults;errno=windErrno;return -1;}
    return std::fseek(file,offset,whence);
}
}
#include "initial_fall.hpp"
int main(int argc,char**argv)
{
    {
        RoomAudioSerial edge;
        check(!edge.observe(7,3),"first room serial establishes its baseline");
        check(edge.observe(7,4)&&!edge.observe(7,4),"a real event dispatches once in its room");
        check(!edge.observe(8,0),"room entry serial reset is not another event");
        check(edge.observe(8,1)&&!edge.observe(8,1),"the first real event after room entry dispatches once");
        check(!edge.observe(9,5),"a new room can establish a nonzero startup baseline");
    }
    {
        EnemySourceDepth depth;
        depth.activate(0,.006f,0,17);
        check(depth.value(0)==0&&depth.value(.499)==0,"SetZ preserves serialized startup depth during scaled wait");
        const float sampled=depth.value(.5);
        check(sampled>=.006f&&sampled<=.006f+.000999900046736002f,"SetZ samples the original Buzzer interval");
        check(depth.value(100)==sampled&&depth.value(.5)==sampled,"SetZ samples once per activation");
        depth.activate(sampled,.006f,2,19);
        check(depth.value(2)==sampled&&depth.value(2.499)==sampled,
              "source re-enable retains previous depth during its new scaled wait");
        depth.activate(.009f,.001f,10,18);
        check(depth.value(10)==.009f&&depth.value(10.499)==.009f,"reactivation starts a fresh scaled wait");
        check(depth.value(10.5)>=.001f&&depth.value(10.5)<=.001f+.000999900046736002f,
              "SetZ accepts the other authored component range without guessing a winner");
        check(enemyLoopMix(EnemyClip::Buzzer,0,0,12).gain==0,"enemy range includes actual world depth");
        check(enemyLoopMix(EnemyClip::Buzzer,0,0,std::numeric_limits<float>::infinity()).gain==0,
              "nonfinite source depth cannot reach the mixer");
        EnemyAudioEvents events;
        ActorAudioState source{17,true,true,false,false,0,0,0,0,20,0};
        events.observe(source);
        check(events.voices().voices()[0].active&&events.voices().voices()[0].owner==17,"Buzzer loop started");
        const auto generation=events.voices().voices()[0].generation;
        source.sourceDepth=12;
        events.observe(source);
        check(events.voices().voices()[0].gain==0&&events.voices().voices()[0].generation==generation,
              "continuing Buzzer voice updates depth without restarting PCM");
    }
    {
        AudioVoices pool;
        check(pool.startLoop(EnemyClip::Crawler,1,0),"loop established before room burst");
        const auto first=pool.playCustom(0x40000001u,1000,.5f,.9f);
        const auto second=pool.playCustom(0x40000002u,1001,.7f,1.1f);
        check(first!=second&&first>=AudioVoices::LoopVoiceCount&&second<AudioVoices::VoiceCount,
              "simultaneous room cues get distinct real transient voices");
        check(pool.voices()[first].sourceId==0x40000001u&&pool.voices()[first].gain==.5f&&
              pool.voices()[first].pitch==.9f,"custom source retains identity gain and pitch");
        for(unsigned i=2;i<AudioVoices::TransientVoiceCount;++i)
            check(pool.playCustom(0x40000001u+i,1000+i,1,1)<AudioVoices::VoiceCount,"room burst fills bounded pool");
        check(pool.playAtPitch(EnemyClip::EnemyDamage,2000,1),"resident cue can steal oldest custom voice");
        check(!pool.voices()[first].sourceId&&pool.voices()[second].sourceId==0x40000002u,
              "shared oldest-steal policy retains other simultaneous room tails");
        check(pool.voices()[0].active&&pool.voices()[0].loop,"room burst preserves protected loops");
        check(pool.playCustom(0,1,1,1)==AudioVoices::VoiceCount&&
              pool.playCustom(1,1,-1,1)==AudioVoices::VoiceCount,"invalid custom audio cannot consume a voice");
        pool.reset();for(const auto& v:pool.voices())check(!v.active,"epoch clears custom and resident voices");
    }

    static_assert(unsigned(EnemyClip::TabletInspect)==52&&unsigned(EnemyClip::GrimmPickup)==65&&
                  unsigned(EnemyClip::HeroDeath)==66&&unsigned(EnemyClip::HeroDeathDetails)==68&&
                  unsigned(EnemyClip::InitialLand)==69&&unsigned(EnemyClip::OpeningSting)==72&&
                  unsigned(EnemyClip::NailTink)==73&&unsigned(EnemyClip::CollapseAfterTutorial)==74&&
                  unsigned(EnemyClip::HeroDash)==75&&unsigned(EnemyClip::SecretDiscovered)==76&&unsigned(EnemyClip::SpiritCast)==77&&
                  unsigned(EnemyClip::StagArrive)==78&&unsigned(EnemyClip::StagVoice)==79&&unsigned(EnemyClip::StagBell)==80&&
                  unsigned(EnemyClip::UumuuZapAntic)==81&&unsigned(EnemyClip::UumuuExplode)==96&&
                  unsigned(EnemyClip::KnightArmour)==97&&unsigned(EnemyClip::KnightLand)==105&&unsigned(EnemyClip::FloorHit)==106&&
                  unsigned(EnemyClip::TownLeverHit)==107&&unsigned(EnemyClip::CityCrestOpen)==108&&unsigned(EnemyClip::CityCrestBump)==110&&
                  unsigned(EnemyClip::StagBellRise)==111&&unsigned(EnemyClip::ShamanPillarShake)==112&&
                  unsigned(EnemyClip::ShamanPillarFinish)==113&&unsigned(EnemyClip::Tiktik)==114&&
                  unsigned(EnemyClip::Gruzzer)==115&&unsigned(EnemyClip::HuskFootstep)==116&&unsigned(EnemyClip::Hatchling)==117&&unsigned(EnemyClip::Hatcher)==118&&
                  unsigned(EnemyClip::CityTollActivate)==119&&unsigned(EnemyClip::CityLiftActivate)==120&&
                  unsigned(EnemyClip::CityLiftArrive)==121&&unsigned(EnemyClip::CityLiftClose)==122&&unsigned(EnemyClip::CityLiftOpen)==123&&
                  unsigned(EnemyClip::JijiKeyTurn)==124&&unsigned(EnemyClip::JijiOpenAntic)==125&&unsigned(EnemyClip::JijiOpenSlamEnd)==126&&
                  unsigned(EnemyClip::HeroWallSlide)==127&&unsigned(EnemyClip::HeroSharpShadow)==132&&
                  unsigned(EnemyClip::HeroRunGrass)==133&&unsigned(EnemyClip::HeroRunWater)==136&&unsigned(EnemyClip::HeroWalk)==137&&unsigned(EnemyClip::Count)==138,
                  "TownLeverHit, Uumuu, False Knight, obstacle, hero movement and footstep clips append after stable resident clip IDs");
    {
        check(stagFeedbackAudioFits(86308,15546966,enemyAudioBankCapBytes,2000000),"New admits measured station mono PCM separately from the base bank");
        check(!stagFeedbackAudioFits(100001,0,enemyAudioBankCapBytes,2000000),"station PCM remains capped");
        check(!stagFeedbackAudioFits(86308,990000,1000000,2000000),"Old preserves its total PCM cap");
        check(!stagFeedbackAudioFits(86308,0,enemyAudioBankCapBytes,enemyAudioLinearReserveBytes+86307),"station PCM preserves linear reserve");
        AudioVoices shamanVoices;ShamanPillarAudio shamanAudio;
        shamanAudio.observe({},true,1,shamanVoices);shamanAudio.observe({1,0,0},true,1,shamanVoices);
        unsigned shamanCount=0;for(const auto& v:shamanVoices.voices())if(v.active&&v.owner==ShamanPillarAudio::owner)++shamanCount;
        check(shamanCount==1,"shaman source hit emits one original switch sound");
        shamanAudio.observe({1,0,0},true,1,shamanVoices);
        shamanCount=0;for(const auto& v:shamanVoices.voices())if(v.active&&v.owner==ShamanPillarAudio::owner)++shamanCount;
        check(shamanCount==1,"latched shaman switch cannot repeat audio");
        shamanAudio.observe({1,1,1},true,1,shamanVoices);
        check(shamanVoices.counters()[unsigned(EnemyClip::ShamanPillarShake)].dispatched==1&&
              shamanVoices.counters()[unsigned(EnemyClip::ShamanPillarFinish)].dispatched==1,"pillar phases dispatch both original room sounds once");
        check(shamanPillarAudioFits(634352,0,0,enemyAudioBankCapBytes,4000000)&&
              shamanPillarAudioFits(121544,634352,0,enemyAudioBankCapBytes,4000000)&&
              !shamanPillarAudioFits(121545,634352,0,enemyAudioBankCapBytes,4000000),"pillar PCM admission preserves exact measured room budget");
        shamanAudio.observe({},false,2,shamanVoices);
        for(const auto& v:shamanVoices.voices())check(!v.active,"room exit clears shaman audio owner");
        AudioVoices voices;StagLeverAudio audio;StagLeverSounds sounds;
        audio.observe(sounds,true,1,voices);sounds.hit=1;audio.observe(sounds,true,1,voices);
        sounds.bell=1;audio.observe(sounds,true,1,voices);audio.observe(sounds,true,1,voices);
        check(voices.counters()[unsigned(EnemyClip::TownLeverHit)].dispatched==1&&
              voices.counters()[unsigned(EnemyClip::StagBellRise)].dispatched==1,"station counters emit each reachable sound exactly once");
        for(const auto& v:voices.voices())if(v.active)check(v.pitch==1,"station retains source fixed pitch");
        audio.observe({},true,2,voices);
        for(const auto& v:voices.voices())check(!v.active,"retry stops station voices without replaying reveal");
        sounds={1,1};audio.observe(sounds,true,2,voices);audio.observe({},false,2,voices);
        for(const auto& v:voices.voices())check(!v.active,"room exit clears station audio owners");
    }
    static_assert(unsigned(EnemyClip::FloorHit)==106,"FloorHit keeps its main clip ID");
    static_assert(streamedEnemyClip(EnemyClip::HeroDeathDetails),
                  "Native stereo death details stream within the unchanged resident PCM cap");
    static_assert(!streamedEnemyClip(EnemyClip::UumuuZapAntic)&&!streamedEnemyClip(EnemyClip::UumuuExplode)&&
                  streamedEnemyClip(EnemyClip::KnightArmour)&&streamedEnemyClip(EnemyClip::KnightLand)&&
                  !streamedEnemyClip(EnemyClip::CityCrestMove),
                  "Uumuu uses its scene PCM bank while False Knight clips stream");
    check(std::abs(2*centeredAudioGain(1)*centeredAudioGain(1)-1)<1e-6f,"centered mono preserves source power across speakers");
    {
        check(cityCrestAudioFits(1194700,0,15546966,enemyAudioBankCapBytes,33528448),"New room PCM fits measured headroom separately from the base bank");
        check(!cityCrestAudioFits(cityCrestAudioCapBytes+1,0,0,enemyAudioBankCapBytes,33528448),"gate PCM retains its own measured cap");
        check(!cityCrestAudioFits(100,0,0,enemyAudioBankCapBytes,enemyAudioLinearReserveBytes+99),"gate PCM preserves mandatory linear reserve");
        check(!cityCrestAudioFits(200000,0,900000,1000000,33528448),"Old retains total bounded PCM admission");
        struct Saved {bool opened=false,closed=false;} saved;
        CityCrestSaveHooks hooks{};hooks.context=&saved;
        hooks.opened=[](void* p){return static_cast<Saved*>(p)->opened;};
        hooks.closed=[](void* p){return static_cast<Saved*>(p)->closed;};
        hooks.slam=[](void* p){static_cast<Saved*>(p)->closed=true;return true;};
        CityCrestRules rules{.3f,.25f,.3f,.3f,.5f,1.5f,2,1.5f,2,7,1.5f,-1,.75f,1.5f,-2,1,9,.05f,30};
        CityCrestDoor door;CityCrestAudio observer;AudioVoices voices;
        auto count=[&](EnemyClip clip){return voices.counters()[unsigned(clip)].dispatched;};
        auto moving=[&](){return std::any_of(voices.voices().begin(),voices.voices().end(),[](const AudioVoice& v){
            return v.active&&v.loop&&v.owner==CityCrestAudio::owner;});};
        check(door.bind(rules,hooks)&&door.open(),"gate sound fixture uses actual controller");
        observer.observe(door.sounds(),true,1,voices);
        observer.mix(voices,0,0,38.05f,50);
        check(std::any_of(voices.voices().begin(),voices.voices().end(),[](const AudioVoice& v){
            return v.active&&v.owner==CityCrestAudio::owner+1&&v.gain>0;}),"spawned opening sound keeps its original position");
        check(std::any_of(voices.voices().begin(),voices.voices().end(),[](const AudioVoice& v){
            return v.active&&v.owner==CityCrestAudio::owner&&v.gain==0;}),"movement source follows the gate independently");
        for(unsigned i=0;i<600;++i){door.update(1.f/60);observer.observe(door.sounds(),true,1,voices);}
        check(count(EnemyClip::CityCrestOpen)==1&&count(EnemyClip::CityCrestMove)==1&&
              count(EnemyClip::CityCrestBump)==1&&!moving(),"gate plays opening once and stops movement at bump");
        check(door.drop(),"gate drop is admitted after opening");
        for(unsigned i=0;i<60;++i){door.update(1.f/60);observer.observe(door.sounds(),true,1,voices);}
        check(count(EnemyClip::StalactiteStart)==1,"gate drop uses original shared stalactite clip once");
        check(door.slam(),"gate slam commits before its sound");
        for(unsigned i=0;i<120;++i){door.update(1.f/60);observer.observe(door.sounds(),true,1,voices);}
        check(count(EnemyClip::InitialLand)==1&&!moving(),"gate impact waits for actual Slammed state");
        saved.opened=true;
        check(door.bind(rules,hooks),"gate retry restores persisted closure");
        observer.observe(door.sounds(),true,2,voices);
        check(count(EnemyClip::CityCrestOpen)==1&&count(EnemyClip::InitialLand)==1&&!moving(),"restored closure never replays gate sounds");
        saved={};check(door.bind(rules,hooks)&&door.open(),"gate interrupt fixture reopens");
        observer.observe(door.sounds(),true,3,voices);check(moving(),"opening enables an actual loop voice");
        check(door.slam(),"opening gate accepts source slam interrupt");
        observer.observe(door.sounds(),true,3,voices);check(!moving(),"slam interrupts movement loop before impact");
        voices.playAtPitch(EnemyClip::NailTink,99,1);
        observer.observe({},false,4,voices);
        check(std::none_of(voices.voices().begin(),voices.voices().end(),[](const AudioVoice& v){return v.active&&CityCrestAudio::owns(v.owner);}),
              "room exit clears every gate-owned transient and loop");
        check(std::any_of(voices.voices().begin(),voices.voices().end(),[](const AudioVoice& v){return v.active&&v.owner==99;}),
              "gate cleanup preserves unrelated audio");
    }
    check(centeredAudioGain(2,.8f)==.8f,"stereo retains authored channel gain");
    check(tutorialAudioMasterGain>0&&1.98f*tutorialAudioMasterGain<1,
          "two overlapping near-full-scale transients retain master headroom");
    {
        EnemyAudioEvents audio;Stalactite stalactite;
        stalactite.cues[unsigned(StalactiteCue::Start)]=1;
        audio.observeStalactite(stalactite,0,1);audio.observeScuttlers(1,0,1);
        ConditionalEvents events;events.mushroomHitSerial=1;audio.observeConditional(events,1);
        audio.observeHeroDeath(true,1);
        stalactite.cues={};audio.observeStalactite(stalactite,0,2);
        unsigned deaths=0,scuttlers=0,conditional=0;
        for(const auto& voice:audio.voices().voices())if(voice.active){
            if(voice.clip==EnemyClip::HeroDeath||voice.clip==EnemyClip::HeroDeathDamage||voice.clip==EnemyClip::HeroDeathDetails){
                ++deaths;check(voice.owner==51,"death layers have a distinct shared-pool owner");
            }
            scuttlers+=voice.clip==EnemyClip::ScuttlerBounce;
            conditional+=voice.clip==EnemyClip::MushroomTalk;
        }
        check(deaths==3&&scuttlers==1&&conditional==1,"stalactite owner reset preserves death, scuttler and conditional cues within six transient slots");
    }
    {
        const auto center=enemyLoopMix(EnemyClip::Crawler,0,0);
        const auto door=linearSpatialMix(0,0,38.71f,39,50);
        check(std::abs(door.gain-std::sqrt(.5f))<.000001f&&door.pan==0,"3D door conserves source power across stereo speakers");
        check(linearSpatialMix(40,0,38.71f,39,50).gain==0,"door tails outside source range are silent");
        for(unsigned dx=0;dx<=100;++dx){
            const auto tablet=tabletHumMix(float(dx),0,38.1f,.874f);
            const auto opposite=tabletHumMix(-float(dx),0,38.1f,.874f);
            check(std::abs(tablet.gain-opposite.gain)<.000001f&&std::abs(tablet.pan+opposite.pan)<.000001f,"tablet spatial curve mirrors across camera");
            if(dx>=45)check(tablet.gain==0&&shinyLoopMix(float(dx),0,38.1f).gain==0&&shadeLoopMix(float(dx),0).gain==0,"localized loops beyond authored range are silent");
        }
        check(std::abs(shinyLoopMix(0,0,38.1f).gain-std::sqrt(.5f))<.000001f,"shiny clamps to its authored first key");
        check(shadeLoopMix(0,0).gain<.36f&&shadeLoopMix(0,0).gain>.35f,"Shade source first key is about half amplitude");
        AudioVoices doorVoices;
        doorVoices.playAtPitch(EnemyClip::GreatDoorHit2,33,1);
        doorVoices.playAtPitch(EnemyClip::GreatDoorBreak,33,1);
        doorVoices.updateOwnerMix(33,door);
        for(const auto& voice:doorVoices.voices())if(voice.active)
            check(voice.gain==door.gain&&voice.pan==0,"hit and crack share source attenuation");
        check(std::abs(center.gain-.345644f)<.000002f&&center.pan==0,"crawler clamps to first custom key at listener depth");
        const float edge=std::sqrt(50.f*50.f-38.1f*38.1f);
        // Independent cubic coefficients fitted to the two source keys/tangents.
        for(const auto& sample:std::array<std::array<float,2>,3>{{{{42,.316438587f}},{{45,.185260889f}},{{48,.045484842f}}}})
            check(std::abs(enemyLoopMix(EnemyClip::Crawler,0,std::sqrt(sample[0]*sample[0]-38.1f*38.1f)).gain-sample[1])<.000002f,
                "crawler interior custom curve matches serialized key values and tangents");
        for(auto clip:{EnemyClip::Crawler,EnemyClip::Buzzer}){
            float previous=1;
            for(unsigned step=0;step<=1000;++step){
                const float dx=step*.1f;
                const auto right=enemyLoopMix(clip,dx,0),left=enemyLoopMix(clip,-dx,0);
                const auto vertical=enemyLoopMix(clip,0,dx);
                const float l=right.gain*(1-right.pan),r=right.gain*(1+right.pan);
                check(right.gain<=previous+.000001f&&right.gain>=0,"enemy loop attenuation is bounded and monotone");
                check(std::abs(left.gain-right.gain)<.000001f&&std::abs(left.pan+right.pan)<.000001f,"enemy loop stereo is symmetric about camera");
                check(right.pan>=0&&right.pan<=1&&l>=0&&r>=l,"right-hand enemy pans right without negative mix");
                check(std::abs(l*l+r*r-2*vertical.gain*vertical.gain)<.000001f,"panning preserves power at equal 3D distance");
                if(dx>edge)check(right.gain==0&&vertical.gain==0,"loops outside max distance are silent horizontally and vertically");
                previous=right.gain;
            }
        }
        const auto buzzer=enemyLoopMix(EnemyClip::Buzzer,0,0);
        check(std::abs(buzzer.gain-.8f/std::sqrt(2.f))<.000001f,"buzzer keeps authored .8 volume with equal-power center");
        check(enemyLoopMix(EnemyClip::Crawler,std::numeric_limits<float>::quiet_NaN(),0).gain==0,"invalid spatial input cannot reach DSP");
        {
            EnemyAudioEvents isolated;
            ActorAudioState room{};room.owner=16;room.crawler=true;room.injurySerial=1;
            ActorAudioState arena=room;arena.owner=EnemyAudioEvents::ArenaOwner;
            isolated.observe(room);isolated.observe(arena);
            isolated.observe(room);isolated.observe(arena);
            check(isolated.voices().counters()[static_cast<unsigned>(EnemyClip::EnemyDamage)].dispatched==2,
                  "arena and last room crawler retain independent injury snapshots");
            arena.crawler=false;arena.active=arena.alive=true;
            isolated.observe(arena);
            arena.active=false;isolated.observe(arena);
            bool arenaLoop=false;
            for(const auto& voice:isolated.voices().voices())
                arenaLoop|=voice.active&&voice.loop&&voice.owner==EnemyAudioEvents::ArenaOwner;
            check(!arenaLoop,"closing arena stops its independent loop");
            EnemyAudioEvents grouped;
            auto observe=[&](unsigned owner,bool active,float x){
                ActorAudioState s;s.owner=owner;s.crawler=owner<=16;
                s.active=s.alive=active;s.listenerDeltaX=x;grouped.observe(s);
            };
            auto count=[&](){unsigned n=0;for(const auto& v:grouped.voices().voices())n+=v.active&&v.loop;return n;};
            auto find=[&](unsigned owner)->const AudioVoice*{
                for(const auto& v:grouped.voices().voices())if(v.active&&v.owner==owner)return &v;
                return nullptr;
            };
            grouped.beginActorFrame();
            observe(1,true,-5);observe(2,true,0);observe(3,true,5);
            observe(17,true,0);observe(18,true,0);observe(19,true,0);
            grouped.endActorFrame();
            const auto* first=find(0x80000001u);
            check(count()==4&&first,"synchronous crawlers share one loop alongside three buzzers");
            const auto generation=first->generation;
            const auto side=enemyLoopMix(EnemyClip::Crawler,5,0),center=enemyLoopMix(EnemyClip::Crawler,0,0);
            check(std::abs(first->gain-(2*side.gain+center.gain))<.000001f&&std::abs(first->pan)<.000001f,
                  "grouped crawler stereo coefficients equal the independent source sum");
            grouped.beginActorFrame();observe(1,false,0);observe(4,true,5);grouped.endActorFrame();
            first=find(0x80000001u);
            check(count()==5&&first&&first->generation==generation&&find(0x80000002u),
                  "first member death keeps survivor phase and late crawler receives a separate voice");
            check(std::abs(first->gain*(1+first->pan)-(center.gain+side.gain*(1+side.pan)))<.000001f,
                  "surviving group preserves summed right-channel gain");
            grouped.beginActorFrame();observe(2,true,100);observe(3,true,100);grouped.endActorFrame();
            check(find(0x80000001u)->gain==0&&find(0x80000001u)->generation==generation,
                  "inaudible crawler group retains phase");
            grouped.beginActorFrame();observe(2,false,0);observe(3,false,0);grouped.endActorFrame();
            check(!find(0x80000001u)&&count()==4,"last member death releases the old phase group");
            grouped.reset();grouped.beginActorFrame();observe(1,true,0);grouped.endActorFrame();
            check(count()==1&&find(0x80000001u),"retry clears crawler phase groups");
            grouped.reset();grouped.beginActorFrame();
            observe(1,true,-5);observe(2,true,5);observe(17,true,0);grouped.endActorFrame(true);
            const auto completeGeneration=find(0x80000001u)->generation;
            grouped.beginActorFrame();observe(2,true,5);grouped.endActorFrame(true);
            check(count()==1&&find(0x80000001u)&&find(0x80000001u)->generation==completeGeneration,
                  "complete enumeration removes absent crawler member and buzzer but retains survivor phase");
            grouped.beginActorFrame();grouped.endActorFrame(true);
            check(count()==0,"empty complete enumeration stops the final crawler cohort");
        }
        // Every enemy owner can leave/reenter range and change side without a restart.
        for(unsigned owner=1;owner<=32;++owner){
            EnemyAudioEvents events;ActorAudioState state;
            state.owner=owner;state.active=state.alive=true;state.crawler=owner<=16;
            state.listenerDeltaX=100;events.observe(state);
            const auto initial=events.voices().voices()[0];
            check(initial.active&&initial.loop&&initial.gain==0,"out-of-range loop still advances its sample phase");
            state.listenerDeltaX=-10;state.chasePitch=!state.crawler;events.observe(state);
            const auto near=events.voices().voices()[0];
            check(near.generation==initial.generation&&near.gain>0&&near.pan<0,"entering range preserves voice generation and restores left pan");
            check(near.pitch==(state.crawler?1.f:1.25f),"spatial update preserves source chase pitch");
            state.listenerDeltaX=10;events.observe(state);
            check(events.voices().voices()[0].pan>0&&events.voices().voices()[0].generation==initial.generation,"same-gain camera crossing updates pan without restart");
            state.alive=false;events.observe(state);
            check(!events.voices().voices()[0].active,"enemy death still stops its spatial loop");
            events.reset();state.alive=true;events.observe(state);
            check(events.voices().voices()[0].active&&events.voices().voices()[0].pan>0,"retry reestablishes spatial mix");
        }
    }
    {
        EnemyAudioEvents audio;HollowShade shade;shade.state=ShadeState::Fly;
        audio.observeShade(shade,1);audio.observeFury(0,0,true,1);
        audio.observeScuttlers(1,0,1);
        Stalactite stalactite;stalactite.cues[unsigned(StalactiteCue::Start)]=1;
        for(unsigned index:{2u,3u,7u})audio.observeStalactite(stalactite,index,1);
        ConditionalEvents events;events.mushroomHitSerial=events.teleSerial=1;
        audio.observeConditional(events,1);
        // A stalactite epoch reset must also leave the conditional voices alive.
        stalactite.cues={};audio.observeStalactite(stalactite,2,2);
        unsigned loops=0,bugs=0,stals=0,conditional=0;
        for(const auto& voice:audio.voices().voices())if(voice.active){
            loops+=voice.loop;
            if(voice.clip==EnemyClip::ScuttlerBounce){++bugs;check(voice.owner==48,"scuttlers have a distinct shared-pool owner");}
            if(voice.clip==EnemyClip::StalactiteStart){++stals;check(voice.owner==42||voice.owner==43||voice.owner==47,"stalactites retain distinct owners");}
            if(voice.clip==EnemyClip::MushroomTalk){++conditional;check(voice.owner==49,"mushroom owner follows scuttlers");}
            if(voice.clip==EnemyClip::GrimmTeleOut){++conditional;check(voice.owner==50,"Grimmkin owner follows mushroom");}
        }
        if(loops!=2||bugs!=1||stals!=3||conditional!=2)
            std::fprintf(stderr,"Combined voices: loops=%u bugs=%u stalactites=%u conditional=%u\n",loops,bugs,stals,conditional);
        check(loops==2&&bugs==1&&stals==3&&conditional==2,"conditional and stalactite epoch resets preserve unrelated shared voices");
        audio.reset();
        for(const auto& voice:audio.voices().voices())check(!voice.active,"combined retry clears every shared voice");
        audio.observeConditional(events,1);
        check(audio.voices().counters()[unsigned(EnemyClip::MushroomTalk)].dispatched==2&&
              audio.voices().counters()[unsigned(EnemyClip::GrimmTeleOut)].dispatched==2,
              "retry resets conditional cue snapshots with the main snapshots");
    }
    {
        InitialFallPresentation fall;EnemyAudioEvents audio;
        audio.observeInitialFall(fall,1);
        fall.update(RoomPhase::InitialLand,0);audio.observeInitialFall(fall,1);
        fall.update(RoomPhase::InitialLand,.75f);audio.observeInitialFall(fall,1);
        fall.update(RoomPhase::InitialFlock,0);audio.observeInitialFall(fall,1);
        fall.update(RoomPhase::InitialFlock,0);fall.update(RoomPhase::InitialFlock,.74f);
        check(fall.cues()[2]==0,"delayed bird waits for scaled .75 seconds");
        fall.update(RoomPhase::InitialFlock,.01f);audio.observeInitialFall(fall,1);
        fall.update(RoomPhase::InitialFlock,3);audio.observeInitialFall(fall,1);
        audio.observeInitialFall(fall,1);
        for(auto clip:{EnemyClip::InitialLand,EnemyClip::InitialBird3,EnemyClip::InitialBird2,EnemyClip::OpeningSting})
            check(audio.voices().counters()[unsigned(clip)].dispatched==1,"initial fall cues dispatch once through shared voices");
        // AudioPlayer clears the shared pool when TutorialSession increments its epoch.
        fall.reset();audio.reset();audio.observeInitialFall(fall,2);
        for(const auto& voice:audio.voices().voices())check(!voice.active,"retry stops initial fall voices");
        fall.update(RoomPhase::InitialLand,0);audio.observeInitialFall(fall,2);
        check(audio.voices().counters()[unsigned(EnemyClip::InitialLand)].dispatched==2,"new scene can play landing again");
    }
    {
        // Original Tutorial main AudioSources: linear 39..50, blend/volume 1,
        // source Z .01, camera listener Z -38.1. UpBreak uses a new 2D source.
        EnemyAudioEvents spatial;Stalactite source;source.position={100,0};
        source.state=StalactiteState::Falling;
        source.cues[unsigned(StalactiteCue::Start)]=1;
        spatial.observeStalactite(source,0,1,0,0);
        auto mainVoice=[&]() -> const AudioVoice* {
            for(const auto& v:spatial.voices().voices())
                if(v.active&&v.owner==40&&v.clip==EnemyClip::StalactiteStart)return &v;
            return nullptr;
        };
        const auto* voice=mainVoice();
        check(voice&&voice->gain==0,"far stalactite start is silent at dispatch");
        const auto generation=voice?voice->generation:0;
        spatial.observeStalactite(source,0,1,100,0);
        voice=mainVoice();
        check(voice&&std::abs(voice->gain-std::sqrt(.5f))<1e-6f&&voice->pan==0,
              "near stalactite start uses original linear rolloff and source Z");
        check(voice&&voice->generation==generation,"camera movement preserves one-shot phase");
        spatial.observeStalactite(source,0,1,80,0);
        voice=mainVoice();
        const double distance=std::sqrt(20.*20.+38.11*38.11);
        const double amplitude=(50.-distance)/11.;
        const double left=amplitude*std::sqrt((1.-20./distance)*.5);
        const double right=amplitude*std::sqrt((1.+20./distance)*.5);
        check(voice&&std::abs(voice->gain-(left+right)*.5)<1e-6&&
              std::abs(voice->pan-(right-left)/(right+left))<1e-6,
              "playing stalactite one-shot follows moving camera every frame");
        source.position={200,0};++source.cues[unsigned(StalactiteCue::Hit)];
        spatial.observeStalactite(source,0,1,100,0);
        unsigned silent=0;
        for(const auto& v:spatial.voices().voices())if(v.active&&v.owner==40){
            ++silent;check(v.gain==0,"moving main source attenuates start and hit together");
        }
        check(silent==2,"both main-source one-shots are retained while silent");
        source.state=StalactiteState::Embedded;
        spatial.observeStalactite(source,0,1,100,0);
        for(const auto& v:spatial.voices().voices())
            check(!v.active,"main AudioSource stops when original object deactivates on landing");
        source.state=StalactiteState::Broken;++source.cues[unsigned(StalactiteCue::UpBreak)];
        spatial.observeStalactite(source,0,1,0,0);
        bool detached=false;
        for(const auto& v:spatial.voices().voices())if(v.active){
            detached=true;check(v.clip==EnemyClip::StalactiteBreak&&v.gain==1&&v.pan==0,
                "upward break keeps Unity new AudioSource default 2D blend");
        }
        check(detached,"upward break survives the main source deactivation");
    }
    {
        EnemyAudioEvents audio;Stalactite actor;
        for(unsigned owner=0;owner<8;++owner){
            actor.cues={};audio.observeStalactite(actor,owner,1);
            for(auto cue:{StalactiteCue::Start,StalactiteCue::Hit,StalactiteCue::UpBreak}){
                ++actor.cues[unsigned(cue)];audio.observeStalactite(actor,owner,1);
                const auto before=audio.voices().counters();audio.observeStalactite(actor,owner,1);
                for(unsigned c=0;c<before.size();++c)check(before[c].dispatched==audio.voices().counters()[c].dispatched,"stalactite audio does not replay unchanged cues");
            }
        }
        for(auto clip:{EnemyClip::StalactiteStart,EnemyClip::StalactiteHit,EnemyClip::StalactiteBreak})
            check(audio.voices().counters()[unsigned(clip)].dispatched==8,"source cue reaches all eight through existing voice pool");
        ++actor.cues[unsigned(StalactiteCue::Break)];audio.observeStalactite(actor,7,1);
        bool embeddedSound=false;
        for(const auto& v:audio.voices().voices())if(v.active&&v.clip==EnemyClip::StalactiteBreak&&v.owner==47){
            embeddedSound=true;check(v.pitch>=.9f&&v.pitch<=1.1f,"embedded break uses source pitch range");
        }
        check(embeddedSound,"embedded break reaches the existing voice pool");
        audio.reset();actor.cues={};audio.observeStalactite(actor,0,2);
        for(const auto&v:audio.voices().voices())check(!v.active,"retry leaves no detached stalactite sound");
    }
    {
        EnemyAudioEvents events;HollowShade shade;shade.state=ShadeState::Idle;events.observeShade(shade,1);
        shade.state=ShadeState::Startle;shade.startleSerial=1;
        events.observeShade(shade,1);events.observeShade(shade,1);
        check(events.voices().counters()[unsigned(EnemyClip::ShadeStartle)].dispatched==1,"shade startle emits once");
        shade.state=ShadeState::Fly;events.observeShade(shade,1);events.observeShade(shade,1);
        check(events.voices().counters()[unsigned(EnemyClip::ShadeFly)].dispatched==1,"shade flight owns one loop");
        EnemyAudioEvents reload;reload.observeShade(shade,1);
        shade.state=ShadeState::Idle;reload.observeShade(shade,2);
        for(const auto& voice:reload.voices().voices())check(!voice.active||voice.clip!=EnemyClip::ShadeFly,"scene epoch change stops old shade flight loop");
        shade.state=ShadeState::Fly;
        shade.state=ShadeState::SlashAntic;shade.slashSerial=1;events.observeShade(shade,1);
        check(events.voices().counters()[unsigned(EnemyClip::ShadeSword)].dispatched==1,"shade slash cue follows attack edge");
        shade.state=ShadeState::RecoveryBlow;shade.blowSerial=1;events.observeShade(shade,1);events.observeShade(shade,1);
        check(events.voices().counters()[unsigned(EnemyClip::ShadeExplode)].dispatched==1&&
              events.voices().counters()[unsigned(EnemyClip::ShadeScream)].dispatched==1,"recovery cues emit once");
        for(const auto& voice:events.voices().voices())check(!voice.active||voice.clip!=EnemyClip::ShadeFly,"recovery stops flight loop");
        shade={};events.observeShade(shade,2);shade.state=ShadeState::Startle;shade.startleSerial=1;events.observeShade(shade,2);
        check(events.voices().counters()[unsigned(EnemyClip::ShadeStartle)].dispatched==2,"retry permits a new shade startle");
        const auto active=[&](EnemyClip clip){for(const auto& voice:events.voices().voices())if(voice.active&&voice.clip==clip)return true;return false;};
        shade.state=ShadeState::Fly;events.observeShade(shade,2);events.observeFury(0,0,true,2);
        check(active(EnemyClip::ShadeFly)&&active(EnemyClip::ShinyLoop),"Shade flight and Fury shiny occupy independent existing loop slots");
        shade.state=ShadeState::Idle;events.observeShade(shade,2);
        check(active(EnemyClip::ShinyLoop)&&!active(EnemyClip::ShadeFly),"stopping Shade flight preserves shiny loop");
        shade.state=ShadeState::Fly;events.observeShade(shade,2);events.observeFury(1,1,false,2);
        check(active(EnemyClip::ShadeFly)&&active(EnemyClip::ShinyPickup)&&!active(EnemyClip::ShinyLoop),"Fury pickup preserves Shade flight");
        shade.state=ShadeState::Idle;events.observeShade(shade,3);
        check(active(EnemyClip::ShinyPickup),"Shade epoch reset preserves detached Fury pickup tail");
        Stalactite stalactite;
        shade.state=ShadeState::Fly;events.observeShade(shade,3);events.observeFury(0,0,true,3);
        for(auto cue:{StalactiteCue::Start,StalactiteCue::Hit,StalactiteCue::Break})
            ++stalactite.cues[unsigned(cue)];
        events.observeStalactite(stalactite,0,3);
        check(active(EnemyClip::ShadeFly)&&active(EnemyClip::ShinyLoop)&&
              active(EnemyClip::StalactiteStart)&&active(EnemyClip::StalactiteHit)&&active(EnemyClip::StalactiteBreak),
              "stalactite transients preserve Shade and Fury loops in the shared pool");
        events.reset();
        for(const auto& voice:events.voices().voices())check(!voice.active,"combined retry clears every voice");
        events.observeStalactite(stalactite,0,4);events.observeShade(shade,4);events.observeFury(0,0,true,4);
        check(active(EnemyClip::ShadeFly)&&active(EnemyClip::ShinyLoop)&&active(EnemyClip::StalactiteStart),
              "combined retry rearms main and stalactite audio snapshots");
    }

    {
        static_assert(audioChannelLayoutValid(),"all sources fit disjoint real DSP channels");
        static_assert(AudioVoices::EnemyLoopVoiceCount==6&&AudioVoices::TransientVoiceCount==6,"preserve main enemy capacity");
        static_assert(windFirstChannel+windChannelCount<=10,"wind channels cannot alias decor/plant or enemy voices");
        FootstepAudioSlot steps;
        check(steps.select(4,false),"running footsteps claim shared channel");
        check(!steps.shouldStop(true,false),"continuous running retains footsteps");
        check(steps.shouldStop(true,true),"landing while moving stops footsteps before soft landing claims the channel");
        check(steps.shouldStop(false,false),"leaving running stops footsteps");
        check(!steps.select(1,true),"guard rejects a landing while footsteps still occupy the channel");
        check(steps.select(1,false),"airborne footstep stop frees channel for soft landing");
        check(!steps.shouldStop(true,true),"landing tail is never mistaken for running footsteps");
        check(!steps.select(4,true),"queued and playing soft landing block footsteps");
        check(steps.clip()==1,"rejected footsteps preserve the landing tail");
        check(steps.select(1,true),"repeated soft landing retains source restart behavior");
        check(steps.select(4,false),"completed landing releases channel for running");
        steps.started(10,2.033333333);
        check(steps.playing(12.03),"running source retains its authored tail");
        check(!steps.playing(12.034),"source end does not wait for delayed DSP completion feedback");
        check(steps.select(4,steps.playing(12.034)),"expired running source restarts on the next update");
        steps.started(12.034,.2);
        check(!steps.select(1,steps.playing(12.1)),"authored playback deadline still protects channel ownership");
        steps.reset();check(steps.clip()==FootstepAudioSlot::Invalid,"retry clears footstep ownership");
        check(!steps.playing(0),"retry clears the source deadline");
        // Every sequence of 5 slash variants at the fastest supported cadence.
        const float duration[]={.277f,.239f,.277f,.309f,.277f};
        for(unsigned sequence=0;sequence<3125;++sequence){
            SlashAudioSlots slots;std::array<float,2> ends{};unsigned choices=sequence;
            for(unsigned step=0;step<5;++step){const unsigned variant=choices%5;choices/=5;
                const float now=step*tuning::quickAttackCooldown;
                const auto slot=slots.select(5+variant,{{ends[0]>now,ends[1]>now}});
                check(slot!=SlashAudioSlots::Invalid,"all slash variants preserve tails without stealing enemy/wind channels");
                ends[slot]=now+duration[variant];
            }
        }
        check(sceneAudioId("Town")==SceneAudioId::Dirtmouth&&
              sceneAudioId("Crossroads_01")==SceneAudioId::Crossroads&&
              sceneAudioId("Crossroads_07")==SceneAudioId::Crossroads&&
              sceneAudioId("Crossroads_ShamanTemple")==SceneAudioId::ShamanTemple&&
              sceneAudioId("Tutorial_01")==SceneAudioId::Tutorial&&
              sceneAudioId("Fungus1_01")==SceneAudioId::Greenpath&&
              sceneAudioId("Fungus1_06")==SceneAudioId::Greenpath&&
              sceneAudioId("Fungus1_01b")==SceneAudioId::GreenpathSub&&
              sceneAudioId("Fungus1_03")==SceneAudioId::GreenpathSub&&
              sceneAudioId("Fungus1_04_boss")==SceneAudioId::Silent&&
              sceneAudioId(nullptr)==SceneAudioId::Silent&&
              sceneAudioId("unknown")==SceneAudioId::Silent,"room names select area audio safely");
        for(unsigned i=0;i<static_cast<unsigned>(SceneAudioId::Count);++i){
            const auto id=static_cast<SceneAudioId>(i);
            for(unsigned epoch:{0u,1u,17u,0x00ffffffu})for(bool active:{false,true}){
                const auto command=sceneAudioCommand(epoch,active,id);
                check(sceneAudioCommandId(command)==id&&sceneAudioCommandEpoch(command)==epoch&&
                      bool(command&1)==active,"all scene profiles survive worker mailbox without corrupting epochs");
            }
            const auto& profile=sceneAudioProfile(id);
            check((profile.musicMask&~profile.mask)==0,"volume routing only addresses admitted streams");
            for(unsigned slot=0;slot<WindCue::ChannelCount;++slot)
                check(bool(profile.files[slot])==bool(profile.mask&(1u<<slot)),"admitted stream has an exact file");
        }
        check(sceneAudioCommandId(sceneAudioCommand(17,true,static_cast<SceneAudioId>(255)))==SceneAudioId::Silent,
              "invalid profile cannot corrupt worker epoch");
        const auto& greenpath=sceneAudioProfile(SceneAudioId::Greenpath);
        const auto& greenpathSub=sceneAudioProfile(SceneAudioId::GreenpathSub);
        const auto& temple=sceneAudioProfile(SceneAudioId::ShamanTemple);
        check(temple.mask==3&&temple.musicMask==0&&temple.gains[0]==1&&temple.gains[1]==1&&
              std::strcmp(temple.files[0],"wind-cave_wind_loop.bin")==0&&
              std::strcmp(temple.files[1],"wind-cave_noises.bin")==0&&!temple.files[2],
              "Temple selects both audible Cave sources without inheriting Crossroads music");
        check(greenpath.mask==7&&greenpath.musicMask==6&&greenpath.gains[0]==1&&
              greenpathSub.mask==7&&greenpathSub.musicMask==6&&greenpathSub.gains[0]==1&&
              greenpath.gains[1]==1&&greenpath.gains[2]==1&&
              std::abs(greenpathSub.gains[1]-std::pow(10.f,-59.606762f/20))<1e-8f&&
              std::abs(greenpathSub.gains[2]-std::pow(10.f,.025578512f/20))<1e-6f,
              "Greenpath retains authored ambience and Main/Sub gains with separate volume routing");
        {
            // Switch real PCM files through the same selector used by NDSP.
            // Reading past EOF also checks that a scene change discards phase.
            WindPcmStream stream;
            unsigned sample=0;
            for(auto id:{SceneAudioId::Tutorial,SceneAudioId::Dirtmouth,SceneAudioId::Crossroads,
                         SceneAudioId::Greenpath,SceneAudioId::GreenpathSub}){
                const auto& profile=sceneAudioProfile(id);
                const unsigned slot=(profile.mask&4)?2:1;
                const unsigned rate=id==SceneAudioId::Tutorial?48000:44100;
                const std::string path=std::string("build/host/")+profile.files[slot];
                std::vector<unsigned char> bytes(24);
                std::memcpy(bytes.data(),"HKAW",4);put(bytes,4,rate,4);put(bytes,8,2,4);put(bytes,12,2,4);
                put(bytes,16,++sample,4);put(bytes,20,sample+10,4);write(path.c_str(),bytes);
                check(stream.openScene("build/host",id,slot)&&stream.sampleRate()==rate,"area stream opens selected native music/ambience file");
                std::array<unsigned char,12> pcm{};
                check(stream.read(pcm.data(),pcm.size())&&pcm[0]==sample&&pcm[4]==sample+10&&pcm[8]==sample,
                      "switching scene changes PCM and loops without previous stream data");
                stream.close();put(bytes,4,rate==48000?44100:48000,4);write(path.c_str(),bytes);
                check(!stream.openScene("build/host",id,slot)&&stream.frames()==0,
                      "scene selection rejects a nonnative clip rate across reused room profiles");
                std::remove(path.c_str());
            }
            {
                // Tutorial's other active queue is Cave Wind at native 44.1 kHz.
                const auto& tutorial=sceneAudioProfile(SceneAudioId::Tutorial);
                constexpr unsigned slot=0,rate=44100;
                const std::string path=std::string("build/host/")+tutorial.files[slot];
                std::vector<unsigned char> bytes(24);
                std::memcpy(bytes.data(),"HKAW",4);put(bytes,4,rate,4);put(bytes,8,2,4);put(bytes,12,2,4);
                put(bytes,16,++sample,4);put(bytes,20,sample+10,4);write(path.c_str(),bytes);
                check(stream.openScene("build/host",SceneAudioId::Tutorial,slot)&&stream.sampleRate()==rate,
                      "Tutorial Cave Wind opens at its native 44.1 kHz rate");
                stream.close();put(bytes,4,48000,4);write(path.c_str(),bytes);
                check(!stream.openScene("build/host",SceneAudioId::Tutorial,slot)&&stream.frames()==0,
                      "Tutorial Cave Wind rejects a nonnative 48 kHz header");
                std::remove(path.c_str());
            }
            check(!stream.openScene("build/host",SceneAudioId::Silent,2)&&stream.frames()==0,
                  "silent scene releases previous music");
        }
        // Source cue identity, rather than a room epoch or snapshot gain, owns playback.
        for(auto from:{SceneAudioId::Tutorial,SceneAudioId::ShamanTemple,SceneAudioId::Greenpath,SceneAudioId::GreenpathSub})
            for(auto to:{SceneAudioId::Tutorial,SceneAudioId::ShamanTemple,SceneAudioId::Greenpath,SceneAudioId::GreenpathSub})
                if(sceneAudioKeepsPhase(from,to)){
                    const auto& a=sceneAudioProfile(from);const auto& b=sceneAudioProfile(to);
                    check(a.mask==b.mask&&a.musicMask==b.musicMask,"continuous cue retains channel admission and routing");
                    for(unsigned i=0;i<WindCue::ChannelCount;++i)
                        check((!a.files[i]&&!b.files[i])||(a.files[i]&&b.files[i]&&std::strcmp(a.files[i],b.files[i])==0),
                              "continuous cue never reuses a queue for a different source clip");
                }
        check(!sceneAudioKeepsPhase(SceneAudioId::Greenpath,SceneAudioId::Dirtmouth)&&
              !sceneAudioKeepsPhase(SceneAudioId::Tutorial,SceneAudioId::Greenpath)&&
              !sceneAudioKeepsPhase(SceneAudioId::Count,SceneAudioId::Count),"different or invalid cues cannot retain playback");
        WindCue continuous;
        continuous.scene(1,true,SceneAudioId::Greenpath);continuous.advance(.25f);
        continuous.scene(2,true,SceneAudioId::GreenpathSub);
        for(const auto& c:continuous.channels())check(c.playing&&c.gain==.5f,"Main/Sub transition retains running stems and their envelope");
        continuous.advance(.25f);continuous.scene(3,true,SceneAudioId::Greenpath);
        for(const auto& c:continuous.channels())check(c.playing&&c.gain==1,"same-cue room entry does not restart its fade");
        continuous.scene(4,false,SceneAudioId::Greenpath);continuous.advance(.5f);
        for(const auto& c:continuous.channels())check(!c.playing,"leaving shared cue still stops all stems after bounded fade");
        WindCue areaCue;
        areaCue.scene(1,true,SceneAudioId::Dirtmouth);areaCue.advance(1);
        areaCue.scene(1,true,SceneAudioId::Crossroads);
        check(areaCue.channels()[2].playing&&areaCue.channels()[2].gain==0,
              "scene id changes cue even when room epoch is unchanged");
        areaCue.scene(1,true,SceneAudioId::Silent);areaCue.advance(1);
        for(const auto& c:areaCue.channels())check(!c.playing,"unsupported room leaves no area stream playing");
        areaCue.scene(2,true,SceneAudioId::Greenpath);areaCue.advance(1);
        check(areaCue.channels()[0].playing&&areaCue.channels()[1].playing&&areaCue.channels()[2].playing,
              "Greenpath starts its native ambience and two admitted music stems");
        areaCue.scene(2,false,SceneAudioId::Greenpath);areaCue.advance(WindCue::TransitionSeconds);
        for(const auto& c:areaCue.channels())check(!c.playing,"room music ends after bounded deactivation fade");
        areaCue.scene(3,true,SceneAudioId::ShamanTemple);areaCue.advance(1);
        check(areaCue.channels()[0].playing&&areaCue.channels()[1].playing&&!areaCue.channels()[2].playing,
              "Temple replaces the three-stream room with exactly two ambience streams");
        areaCue.scene(3,false,SceneAudioId::ShamanTemple);areaCue.advance(WindCue::TransitionSeconds);
        for(const auto& c:areaCue.channels())check(!c.playing,"Temple ambience has bounded room-exit lifetime");
        WindCue cue;
        const auto& tutorial=sceneAudioProfile(SceneAudioId::Tutorial);
        check(tutorial.mask==3&&tutorial.musicMask==0&&tutorial.gains[0]==1&&tutorial.gains[1]==1&&
              std::strcmp(tutorial.files[0],"wind-cave_wind_loop.bin")==0&&
              std::strcmp(tutorial.files[1],"wind-cave_noises.bin")==0&&!tutorial.files[2],
              "Tutorial dependency-resolved Cave cue admits sources 1151/1345 at 0 dB");
        const auto tutorialChannels=[&](float gain,const char* message){
            for(unsigned i=0;i<WindCue::ChannelCount;++i)
                check(cue.channels()[i].playing==(i<2)&&cue.channels()[i].gain==(i<2?gain:0),message);
        };
        cue.scene(1,true);
        tutorialChannels(0,"Tutorial starts two source loops and leaves the spare queue idle");
        cue.advance(.25f);
        tutorialChannels(.5f,"halfway through source transition");
        cue.scene(1,true);cue.advance(.25f);
        tutorialChannels(1,"same scene cannot restart fade or phase");
        cue.apply(1);cue.advance(.25f);
        check(cue.channels()[0].gain==1&&cue.channels()[1].gain==.5f,"disabled channels fade while enabled channel continues");
        cue.apply(7);cue.advance(.25f);
        check(cue.channels()[1].playing&&cue.channels()[1].gain==.75f,"new cue cancels pending stop without restart");
        cue.advance(.25f);cue.scene(1,false);cue.advance(.499f);
        for(const auto& c:cue.channels())check(c.playing&&c.gain>0,"exit retains sources until realtime .5 seconds");
        cue.advance(.0011f);
        for(const auto& c:cue.channels())check(!c.playing&&c.gain==0,"exit stops every disabled source");
        cue.scene(2,true);cue.advance(.25f);cue.scene(3,true);
        tutorialChannels(.5f,"room epoch alone keeps the original cue and its current envelope");
        cue.reset();for(const auto& c:cue.channels())check(!c.playing,"release clears all sources");
        // All channel masks and a range of update rates obey the same .5 s rule.
        for(unsigned mask=0;mask<8;++mask)for(unsigned steps:{1u,5u,60u,240u}){
            cue.reset();cue.apply(7);cue.advance(1);cue.apply(mask);
            for(unsigned n=0;n<=steps;++n)cue.advance(.5f/steps);
            for(unsigned i=0;i<3;++i)check(cue.channels()[i].playing==bool(mask&(1u<<i)),"every mask/step size reaches authored cue");
        }
        {
            const char* path="build/host/oneshot-fixture.wav";
            constexpr unsigned payload=2*16384+28;
            std::vector<unsigned char> wav(44+payload);
            std::memcpy(wav.data(),"RIFF",4);put(wav,4,payload+36,4);
            std::memcpy(wav.data()+8,"WAVEfmt ",8);put(wav,16,16,4);
            put(wav,20,1,2);put(wav,22,2,2);put(wav,24,44100,4);
            put(wav,28,176400,4);put(wav,32,4,2);put(wav,34,16,2);
            std::memcpy(wav.data()+36,"data",4);put(wav,40,payload,4);
            for(unsigned i=44;i<wav.size();++i)wav[i]=(i*37)%251;
            write(path,wav);WindPcmStream stream;
            check(stream.openWave(path),"finite native WAV stream opens");
            std::vector<unsigned char> decoded,chunk(16384,0xcd);unsigned frames=0;
            do{
                std::fill(chunk.begin(),chunk.end(),0xcd);
                check(stream.readOnce(chunk.data(),chunk.size(),frames),"finite chunk reads");
                decoded.insert(decoded.end(),chunk.begin(),chunk.begin()+frames*4);
                check(std::all_of(chunk.begin()+frames*4,chunk.end(),[](unsigned char c){return c==0xcd;}),
                      "final partial chunk never pads or repeats samples");
            }while(frames);
            check(decoded==std::vector<unsigned char>(wav.begin()+44,wav.end())&&stream.wraps()==0,
                  "finite stream delivers every native sample exactly once and ends");
            check(stream.rewind()&&stream.readOnce(chunk.data(),chunk.size(),frames)&&frames==4096,
                  "finite stream can restart on scene retry");
            stream.close();
            WindPcmStream fault(windRead,windSeek);check(fault.openWave(path),"finite fault stream opens");
            windReadFaults=1;
            check(fault.readOnce(chunk.data(),chunk.size(),frames)&&frames==4096&&fault.recoveries()==1&&
                  std::equal(chunk.begin(),chunk.end(),wav.begin()+44),"finite short-read retry preserves sample phase");
            windReadFaults=WindPcmStream::IoAttempts;
            check(!fault.readOnce(chunk.data(),chunk.size(),frames)&&frames==0,
                  "failed finite read cannot submit partial PCM");
            check(fault.rewind()&&fault.readOnce(chunk.data(),chunk.size(),frames),"finite terminal error rewinds cleanly");
            fault.close();wav.pop_back();write(path,wav);
            check(!stream.openWave(path),"truncated native one-shot rejected before playback");
            std::remove(path);
        }
        const char* windPath="build/host/wind-fixture.bin";
        std::vector<unsigned char> data(16+7*4);std::memcpy(data.data(),"HKAW",4);
        put(data,4,44100,4);put(data,8,2,4);put(data,12,7,4);
        for(unsigned i=16;i<data.size();++i)data[i]=i;
        write(windPath,data);WindPcmStream stream;
        check(stream.open(windPath)&&stream.frames()==7,"stream validates native stereo header");
        std::vector<unsigned char> output(4096*4);
        for(unsigned block=0;block<9;++block){
            check(stream.read(output.data(),output.size()),"stream fills complete DMA block across EOF");
            for(unsigned i=0;i<output.size();++i)check(output[i]==data[16+(block*output.size()+i)%28],"loop boundary preserves every stereo sample, no gap or repeat");
        }
        check(stream.wraps()>1000&&stream.rewind()&&stream.wraps()==0,"retry rewinds stream and counters");
        check(stream.read(output.data(),4)&&output[0]==16,"retry resumes at first frame");
        check(!stream.read(output.data(),3),"partial stereo frame rejected");
        stream.close();check(!stream.read(output.data(),4),"cleanup prevents further reads");
        {
            // Load-time prefix cache must make every scene start independent of
            // file latency, including retry after the physical cursor has moved.
            WindPcmStream cached(windRead,windSeek);
            check(cached.open(windPath),"cached wind opens");
            std::array<unsigned char,12> prefix{};
            check(!cached.cachePrefix(prefix.data(),0)&&!cached.cachePrefix(prefix.data(),3)&&
                  !cached.cachePrefix(prefix.data(),32),"cache rejects empty, partial and oversized prefixes");
            check(cached.cachePrefix(prefix.data(),prefix.size()),"wind prefix primes during load");
            check(!cached.cachePrefix(prefix.data(),prefix.size()),"live cache cannot be replaced");
            for(unsigned round=0;round<7;++round){
                const auto reads=windReads,seeks=windSeeks;
                check(cached.rewind()&&cached.read(output.data(),prefix.size()),"every scene restart reads cached queues");
                check(windReads==reads&&windSeeks==seeks,"scene-start queue submission never reads or seeks RomFS");
                check(std::equal(prefix.begin(),prefix.end(),output.begin()),"cached start preserves original stereo samples");
                check(cached.read(output.data(),output.size()),"cached stream continues across physical tail and wraps");
                for(unsigned i=0;i<output.size();++i)
                    check(output[i]==data[16+(prefix.size()+i)%28],"cache/file/wrap boundaries preserve phase byte for byte");
            }
            check(cached.rewind()&&cached.read(output.data(),prefix.size()),"prepare cached handoff failure");
            windSeekFaults=WindPcmStream::IoAttempts;
            check(!cached.read(output.data(),4),"failed cache/file handoff cannot submit stale PCM");
            windSeekFaults=WindPcmStream::IoAttempts;
            check(!cached.rewind(),"cached prefix cannot conceal terminal physical I/O failure");
            windSeekFaults=0;
            check(cached.rewind()&&cached.read(output.data(),output.size()),"successful explicit rewind recovers cached stream");
            for(unsigned i=0;i<output.size();++i)check(output[i]==data[16+i%28],"cache recovery starts at exact first frame");
            cached.close();check(cached.open(windPath)&&cached.read(output.data(),4),"reopen clears non-owning prefix state");
            windReadFaults=WindPcmStream::IoAttempts;
            check(!cached.cachePrefix(prefix.data(),prefix.size()),"load-time prefix read failure rejects startup");
            windReadFaults=0;check(cached.rewind(),"clear priming fault");
        }
        // Faults consume three bytes, so recovery must restore the exact byte
        // position rather than rounding progress to a stereo frame or padding.
        for(int error:{0,EINTR,EAGAIN,EIO}){
            WindPcmStream fault(windRead,windSeek);check(fault.open(windPath),"fault stream opens");
            check(fault.read(output.data(),4),"commit one frame before read faults");
            windErrno=error;windReadFaults=2;
            check(fault.read(output.data(),output.size()),"transient partial reads recover within bound");
            for(unsigned i=0;i<output.size();++i)check(output[i]==data[16+(4+i)%28],"recovery preserves exact PCM phase across wraps");
            check(fault.ioFailures()==2&&fault.recoveries()==1,"failed attempts and recovered operations remain observable");
            const auto& f=fault.failure();
            check(f.operation==WindPcmStream::Read&&f.position==20&&f.requested==24&&f.received==3&&f.error==error,"read diagnostic retains exact failed segment");
            check(fault.wraps()==(4+output.size()-1)/28,"retries do not count as clip wraps");
        }
        WindPcmStream fault(windRead,windSeek);check(fault.open(windPath),"EOF fault stream opens");
        windEof=true;windReadFaults=1;
        check(fault.read(output.data(),output.size()),"unexpected sticky EOF recovers at validated position");
        check(fault.failure().flags==2&&windDirtySeeks==0,"EOF is diagnosed and cleared before recovery seek");
        for(unsigned i=0;i<output.size();++i)check(output[i]==data[16+i%28],"EOF recovery never inserts silence or repeats bytes");
        windReadFaults=WindPcmStream::IoAttempts;const auto before=windReads;
        check(!fault.read(output.data(),output.size()),"persistent truncated input fails closed");
        check(windReads-before==WindPcmStream::IoAttempts,"persistent EOF has bounded work");
        check(!fault.read(output.data(),4)&&windReads-before==WindPcmStream::IoAttempts,"terminal failure cannot continue at a partial cursor");
        windEof=false;check(fault.rewind()&&fault.read(output.data(),28),"explicit retry clears terminal failure");
        windErrno=EIO;windSeekFaults=2;
        check(fault.read(output.data(),4)&&output[0]==16,"transient wrap seek recovers at payload start");
        check(fault.failure().operation==WindPcmStream::Seek&&fault.failure().position==16,"seek diagnostic reports target byte position");
        check(fault.rewind()&&fault.read(output.data(),28),"prepare terminal wrap seek");
        windSeekFaults=WindPcmStream::IoAttempts;const auto seeksBefore=windSeeks;
        check(!fault.read(output.data(),4)&&windSeeks-seeksBefore==WindPcmStream::IoAttempts,"persistent seek failure is bounded");
        check(fault.rewind(),"retry after seek failure starts fresh");
        windErrno=EBADF;windReadFaults=2;const auto readsBefore=windReads;
        check(!fault.read(output.data(),4)&&windReads-readsBefore==1,"permanent read errors are not retried");
        windReadFaults=0;windErrno=EIO;check(fault.rewind(),"reset after permanent error");
        windReadFaults=1;windSeekFaults=2;
        check(fault.read(output.data(),output.size()),"recovery seek itself can recover without changing sample phase");
        for(unsigned i=0;i<output.size();++i)check(output[i]==data[16+i%28],"nested recovery remains byte exact");
        fault.close();check(fault.ioFailures()==0&&fault.recoveries()==0&&fault.failure().operation==0,"reload clears diagnostics");
        const char* atmosPath="build/host/wind-green_path_atmos_loop.bin";
        write(atmosPath,data);
        check(!stream.openScene("build/host",SceneAudioId::Greenpath,0)&&stream.sampleRate()==0,
              "scene admission rejects resampled Greenpath ambience");
        auto native48=data;put(native48,4,48000,4);write(atmosPath,native48);
        check(stream.openScene("build/host",SceneAudioId::Greenpath,0)&&stream.sampleRate()==48000&&
              stream.read(output.data(),output.size()),
              "native 48 kHz ambience retains its rate and loops through fixed buffers");
        for(unsigned i=0;i<output.size();++i)check(output[i]==data[16+i%28],"native-rate loop retains PCM samples");
        stream.close();check(stream.sampleRate()==0,"closing stream clears its native rate");
        std::remove(atmosPath);
        const char* caveNoisePath="build/host/wind-cave_noises.bin";
        write(caveNoisePath,data);
        check(!stream.openScene("build/host",SceneAudioId::ShamanTemple,1)&&stream.sampleRate()==0,
              "Temple rejects a resampled cave_noises clip");
        write(caveNoisePath,native48);
        check(stream.openScene("build/host",SceneAudioId::ShamanTemple,1)&&stream.sampleRate()==48000&&
              stream.read(output.data(),output.size()),"Temple streams the original 48 kHz cave noise");
        for(unsigned i=0;i<output.size();++i)check(output[i]==data[16+i%28],"Temple loop preserves source PCM");
        check(!stream.openScene("build/host",SceneAudioId::ShamanTemple,2)&&stream.sampleRate()==0,
              "Temple has no third stream and releases the previous clip");
        std::remove(caveNoisePath);
        for(unsigned mode=0;mode<6;++mode){auto bad=data;
            if(mode==0)bad[0]=0;
            if(mode==1)put(bad,4,22050,4);
            if(mode==2)put(bad,8,1,4);
            if(mode==3)put(bad,12,0,4);
            if(mode==4)bad.pop_back();
            if(mode==5)put(bad,4,96000,4);
            write(windPath,bad);check(!stream.open(windPath),"invalid or truncated stream fails closed");
        }
        std::remove(windPath);
    }
    const char* path="build/host/audio-fixture.wav";
    std::vector<unsigned char> bytes(48);std::memcpy(bytes.data(),"RIFF",4);put(bytes,4,40,4);std::memcpy(bytes.data()+8,"WAVEfmt ",8);
    put(bytes,16,16,4);put(bytes,20,1,2);put(bytes,22,1,2);put(bytes,24,22050,4);put(bytes,28,44100,4);put(bytes,32,2,2);put(bytes,34,16,2);
    std::memcpy(bytes.data()+36,"data",4);put(bytes,40,4,4);put(bytes,44,123,2);put(bytes,46,65413,2);
    write(path,bytes);PcmSound pcm;check(pcm.load(path)&&pcm.rate==22050&&pcm.channels==1&&pcm.samples.size()==2&&pcm.samples[1]==-123,"PCM16 samples decoded");
    for(unsigned mode=0;mode<6;++mode)
    {
        auto bad=bytes;
        if(mode==0)bad.resize(47);
        if(mode==1)bad[20]=3;
        if(mode==2)bad[22]=3;
        if(mode==3)bad[34]=8;
        if(mode==4)bad.push_back(0);
        if(mode==5)bad[40]=3;
        write(path,bad);check(!pcm.load(path)&&pcm.samples.size()==2&&pcm.samples[1]==-123,"malformed WAV rejected transactionally");
    }
    {
        AudioVoices audio;
        audio.dispatch(EnemySoundEvent::Injury, 7, 0);
        auto voice = audio.voices()[AudioVoices::LoopVoiceCount];
        check(voice.active&&!voice.loop&&voice.clip==EnemyClip::EnemyDamage&&voice.gain==1.0f&&voice.pitch==0.75f,"injury starts damage at minimum pitch");
        const auto oldGeneration=voice.generation;
        audio.dispatch(EnemySoundEvent::Kill, 7, 0xffffffffu);
        check(audio.voices()[AudioVoices::LoopVoiceCount+1].clip==EnemyClip::EnemyDamage&&audio.voices()[AudioVoices::LoopVoiceCount+1].pitch>=0.75f&&audio.voices()[AudioVoices::LoopVoiceCount+1].pitch<=1.25f&&audio.voices()[AudioVoices::LoopVoiceCount+2].clip==EnemyClip::EnemyDeathSword,"kill starts independent damage and sword voices");
        check(audio.counters()[static_cast<unsigned>(EnemyClip::EnemyDamage)].dispatched==2&&audio.counters()[static_cast<unsigned>(EnemyClip::EnemyDeathSword)].dispatched==1,"kill layers counted without deduplication");
        check(audio.finish(AudioVoices::LoopVoiceCount,oldGeneration),"matching one-shot completion reclaims slot");
        audio.dispatch(EnemySoundEvent::Injury, 7, 0xffffffffu);
        const auto replacement=audio.voices()[AudioVoices::LoopVoiceCount];
        check(!audio.finish(AudioVoices::LoopVoiceCount,oldGeneration)&&replacement.generation!=oldGeneration,"stale completion cannot reclaim reused voice");

        audio.reset();
        audio.dispatch(EnemySoundEvent::Startle, 8, 1234);
        const auto startle=audio.voices()[AudioVoices::LoopVoiceCount];
        check(startle.clip>=EnemyClip::Startle01&&startle.clip<=EnemyClip::Startle03&&startle.pitch>=1.2f&&startle.pitch<=1.4f,"startle selects equal variant and pitch range");
        audio.reset();
        audio.dispatch(EnemySoundEvent::CorpseSplat, 8, 5678);
        const auto splat=audio.voices()[AudioVoices::LoopVoiceCount];
        check(splat.clip>=EnemyClip::CorpseSplat01&&splat.clip<=EnemyClip::CorpseSplat03&&splat.gain==1.0f,"corpse splat selects one of three clips");

        audio.reset();
        check(audio.startLoop(EnemyClip::Crawler, 20, 1),"crawler loop starts");
        check(audio.voices()[0].active&&audio.voices()[0].loop&&audio.voices()[0].gain==1.0f,"crawler loop metadata");
        audio.updatePitch(20, 1.3f);
        check(audio.voices()[0].pitch==1.3f,"loop pitch updates by owner");
        audio.dispatch(EnemySoundEvent::BuzzerLoop, 21, 1);
        check(audio.voices()[1].active&&audio.voices()[1].gain==0.8f&&audio.voices()[1].pitch==1.0f,"buzzer loop gain and pitch");
        audio.stopOwner(20);
        check(!audio.voices()[0].active&&audio.voices()[1].active,"dead owner loop stops independently");

        audio.reset();
        for(std::uint32_t i=0;i<AudioVoices::EnemyLoopVoiceCount;++i) check(audio.startLoop(EnemyClip::Crawler,100+i,i),"loop capacity available");
        check(!audio.startLoop(EnemyClip::Buzzer,200,1),"loop pool rejects capacity overflow");
        check(audio.startLoop(EnemyClip::TabletHum,0x10000u,0),"hum retains a dedicated slot at enemy capacity");
        audio.updateLoopGain(0x10000u,2.5f);
        check(audio.voices()[AudioVoices::TabletHumVoice].gain==2.5f,"overlapping tablet fades sum without per-source clipping");
        for(std::uint32_t i=0;i<AudioVoices::TransientVoiceCount+1;++i) audio.dispatch(EnemySoundEvent::Injury,300+i,i);
        check(audio.counters()[static_cast<unsigned>(EnemyClip::EnemyDamage)].stolen==1&&audio.counters()[static_cast<unsigned>(EnemyClip::Buzzer)].dropped==1,"transient overflow steals oldest shot and loop overflow drops");
        for(const auto& item:audio.voices()) check(item.active,"transient steal never reclaims loop");
        const auto loopDispatches=audio.counters()[0].dispatched;
        check(audio.startLoop(EnemyClip::Crawler,100,1)&&audio.counters()[0].dispatched==loopDispatches,"observing an existing loop does not redispatch");
        audio.reset();
        for(const auto& item:audio.voices()) check(!item.active,"reset stops all loop and transient voices");
    }
    {
        EnemyAudioEvents events;
        ActorAudioState actor{};
        actor.owner=1; actor.active=true; actor.alive=true; actor.crawler=true;
        actor.injurySerial=1; actor.killSerial=1;
        events.observe(actor);
        const auto& first=events.voices().voices();
        check(first[0].active&&first[0].loop&&first[0].owner==1,"first actor snapshot starts its loop");
        check(first[AudioVoices::LoopVoiceCount].active&&first[AudioVoices::LoopVoiceCount].clip==EnemyClip::EnemyDamage&&first[AudioVoices::LoopVoiceCount+1].active&&first[AudioVoices::LoopVoiceCount+1].clip==EnemyClip::EnemyDamage&&first[AudioVoices::LoopVoiceCount+2].active&&first[AudioVoices::LoopVoiceCount+2].clip==EnemyClip::EnemyDeathSword,"first observed injury and kill serials dispatch three shots");
        const auto damageDispatched=events.voices().counters()[static_cast<unsigned>(EnemyClip::EnemyDamage)].dispatched;
        events.observe(actor);
        check(events.voices().counters()[static_cast<unsigned>(EnemyClip::EnemyDamage)].dispatched==damageDispatched,"unchanged actor serials do not retrigger");
        actor.active=false; actor.alive=false;
        events.observe(actor);
        check(!events.voices().voices()[0].active&&events.voices().voices()[AudioVoices::LoopVoiceCount].active&&events.voices().voices()[AudioVoices::LoopVoiceCount+1].active&&events.voices().voices()[AudioVoices::LoopVoiceCount+2].active,"death stops loop but preserves detached injury and kill voices");
        actor.active=true; actor.alive=true; actor.chasePitch=true;
        events.observe(actor);
        check(events.voices().voices()[0].active&&events.voices().voices()[0].pitch==1.25f,"actor restart creates one chase-pitched loop");
        actor.chasePitch=false;
        events.observe(actor);
        check(events.voices().voices()[0].pitch==1.0f,"loop pitch returns to normal");
        events.reset();
        check(!events.voices().voices()[0].active&&!events.voices().voices()[AudioVoices::LoopVoiceCount].active,"observer reset clears voices");
        actor.injurySerial=actor.killSerial=0; actor.active=true; actor.alive=true;
        events.observe(actor);
        check(events.voices().voices()[0].active&&!events.voices().voices()[AudioVoices::LoopVoiceCount].active,"reset allows actor to restart with a fresh loop and empty event baseline");

        ActorAudioState buzzer{};
        buzzer.owner=17; buzzer.active=true; buzzer.alive=true; buzzer.crawler=false; buzzer.chasePitch=true;
        events.observe(buzzer);
        check(events.voices().voices()[1].clip==EnemyClip::Buzzer&&events.voices().voices()[1].pitch==1.25f,"buzzer owner gets buzzer loop and chase pitch");
    }
    {
        TerrainBank terrain;TerrainShape shape{};shape.id=7;shape.count=4;shape.bounds={0,0,1,1};terrain.shapes.push_back(shape);
        GreatDoorConfig config{};config.terrainId=7;config.layer=1;config.bounds={0,0,1,1};config.thresholds={4,8,13};config.hitWait=.15f;
        CombatObject object{};GreatDoor door;check(door.bind(config,terrain,object),"Great Door audio fixture binds");door.update(0);
        EnemyAudioEvents events;events.observeGreatDoor(door,11);
        auto count=[&](EnemyClip clip){return events.voices().counters()[static_cast<unsigned>(clip)].dispatched;};
        check(!door.nail({Strike::Right,0}),"zero-damage contact is rejected by Great Door");events.observeGreatDoor(door,11);
        check(count(EnemyClip::GreatDoorHit1)==0&&count(EnemyClip::GreatDoorHit2)==0&&count(EnemyClip::GreatDoorBreak)==0,"rejected contact emits no Great Door audio");
        unsigned seenHit1=0,seenHit2=0,breaks=0;
        for(unsigned hit=1;hit<=13;++hit){
            const auto h1=count(EnemyClip::GreatDoorHit1),h2=count(EnemyClip::GreatDoorHit2),b=count(EnemyClip::GreatDoorBreak);
            check(door.nail({Strike::Right,5}),"Great Door accepts sound-triggering nail");events.observeGreatDoor(door,11);
            check(count(EnemyClip::GreatDoorHit1)+count(EnemyClip::GreatDoorHit2)==h1+h2+1,"each accepted hit dispatches one source hit variant");
            if(count(EnemyClip::GreatDoorHit1)>h1)++seenHit1;else ++seenHit2;
            const bool stageHit=hit==4||hit==8||hit==13;
            check(count(EnemyClip::GreatDoorBreak)==b+(stageHit?1u:0u),"break sound dispatches only at both cracks and final break");
            if(stageHit){
                ++breaks;float hitPitch=-1,breakPitch=-2;unsigned hitGeneration=0,breakGeneration=0;
                for(const auto& voice:events.voices().voices())if(voice.active&&voice.owner==33){
                    if((voice.clip==EnemyClip::GreatDoorHit1||voice.clip==EnemyClip::GreatDoorHit2)&&voice.generation>hitGeneration){hitGeneration=voice.generation;hitPitch=voice.pitch;}
                    if(voice.clip==EnemyClip::GreatDoorBreak&&voice.generation>breakGeneration){breakGeneration=voice.generation;breakPitch=voice.pitch;}
                }
                check(hitGeneration&&breakGeneration&&hitPitch==breakPitch,"stage break inherits the exact accepted hit pitch");
            }
            events.observeGreatDoor(door,11);
            check(count(EnemyClip::GreatDoorHit1)+count(EnemyClip::GreatDoorHit2)==h1+h2+1,"repeated observation does not replay an accepted hit");
            if(hit<13){check(!door.nail({Strike::Right,5}),"HitWait rejects duplicate sound event");events.observeGreatDoor(door,11);door.update(.151f);}
        }
        check(seenHit1&&seenHit2,"both equal-weight source hit variants are exercised");check(breaks==3,"both cracks and final break are audible");
        events.reset();for(const auto& voice:events.voices().voices())check(!voice.active,"audio reset clears Great Door voices");
        const auto h1=count(EnemyClip::GreatDoorHit1),h2=count(EnemyClip::GreatDoorHit2),b=count(EnemyClip::GreatDoorBreak);
        check(door.bind(config,terrain,object),"room reset restores a fresh Great Door");door.update(0);
        events.observeGreatDoor(door,11);events.observeGreatDoor(door,12);
        check(count(EnemyClip::GreatDoorHit1)==h1&&count(EnemyClip::GreatDoorHit2)==h2&&count(EnemyClip::GreatDoorBreak)==b,"room reset and persisted activated state establish silent baseline");
        GreatDoor lateDoor;check(lateDoor.bind(config,terrain,object),"late-observed Great Door binds");lateDoor.update(0);
        check(lateDoor.nail({Strike::Right,5}),"late-observed door accepts its first hit");
        EnemyAudioEvents lateEvents;lateEvents.observeGreatDoor(lateDoor,19);
        check(lateEvents.voices().counters()[static_cast<unsigned>(EnemyClip::GreatDoorHit1)].dispatched+
              lateEvents.voices().counters()[static_cast<unsigned>(EnemyClip::GreatDoorHit2)].dispatched==1,
              "observer initialization catches up the first accepted hit");
    }
    {
        EnemyAudioEvents events;events.observeCocoon(0,0,1,100,0,.15f);
        auto count=[&](EnemyClip clip){return events.voices().counters()[static_cast<unsigned>(clip)].dispatched;};
        events.observeCocoon(1,0,1,100,0,.15f);events.observeCocoon(1,0,1,100,0,.15f);
        check(count(EnemyClip::HealthCocoonMove)==1,"one cocoon move transition dispatches once");
        events.observeCocoon(1,1,1,100,0,.15f);events.observeCocoon(1,1,1,100,0,.15f);
        check(count(EnemyClip::HealthCocoonBreak)==1,"latched cocoon break dispatches once");
        const auto initial=events.voices().voices();
        unsigned tails=0;
        for(const auto& voice:initial)if(voice.active){
            ++tails;
            check(voice.gain==0&&voice.pitch==1&&!voice.loop,"far cocoon tails remain active at exact zero gain");
        }
        check(tails==2,"move and break overlap after shell destruction");
        check(events.voices().playAtPitch(EnemyClip::SecretDiscovered,34,1),"secret owner starts beside cocoon tails");
        // Independent binary64 evaluation of source 8456's serialized Hermite keys.
        const float positions[][3]={{0,0,.15f},{20,0,.15f},{-20,0,.15f},{0,20,0},{100,0,0},{0,0,-3}};
        for(const auto& p:positions){
            events.observeCocoon(1,1,1,p[0],p[1],p[2]);
            const double d=std::sqrt(double(p[0])*p[0]+double(p[1])*p[1]+std::pow(double(p[2])+38.1,2));
            const double span=1-.7167469263076782;
            const double u=std::clamp((d/50-.7167469263076782)/span,0.,1.),u2=u*u,u3=u2*u;
            const double gain=std::max(0.,2*u3-3*u2+1+(u3-2*u2+u)*span*-2.441073179244995+
                (u3-u2)*span*-3.786637544631958);
            const double left=gain*std::sqrt((1-p[0]/d)*.5),right=gain*std::sqrt((1+p[0]/d)*.5);
            for(std::size_t i=0;i<initial.size();++i){
                const auto& voice=events.voices().voices()[i];
                if(initial[i].active){
                    check(voice.active&&voice.generation==initial[i].generation,"live cocoon tails update without restart");
                    check(std::fabs(voice.gain*(1-voice.pan)-left)<2e-6&&
                        std::fabs(voice.gain*(1+voice.pan)-right)<2e-6,"cocoon channels follow original curve, depth and camera motion");
                }
                if(voice.active&&voice.owner==34)check(voice.gain==1&&voice.pan==0,"cocoon mix leaves secret owner unchanged");
            }
        }
        check(count(EnemyClip::HealthCocoonMove)==1&&count(EnemyClip::HealthCocoonBreak)==1,"camera motion does not replay cocoon events");
        events.observeCocoon(0,0,2,0,0,0);
        for(const auto& voice:events.voices().voices())if(voice.active)
            check(voice.owner==34,"epoch change clears only cocoon tails");
        events.observeCocoon(1,1,2,0,0,0);
        check(count(EnemyClip::HealthCocoonMove)==2&&count(EnemyClip::HealthCocoonBreak)==2,"Retry permits fresh cocoon events");
        events.observeCocoon(0,0,2,0,0,0);
        for(const auto& voice:events.voices().voices())if(voice.active)
            check(voice.owner==34,"serial rollback clears only cocoon tails");
        events.reset();events.observeCocoon(0,0,3,0,0,0);
        for(const auto& voice:events.voices().voices())check(!voice.active,"Retry clears cocoon voices");
    }
    {
        EnemyAudioEvents events;events.observeScuttlers(2,2,1);events.observeScuttlers(2,2,1);
        const auto count=[&](EnemyClip clip){return events.voices().counters()[static_cast<unsigned>(clip)].dispatched;};
        check(count(EnemyClip::ScuttlerBounce)==2&&count(EnemyClip::EnemyDamage)==2&&count(EnemyClip::EnemyDeathSword)==2,"scuttler bounce and both death layers dispatch exactly once");
        for(const auto& voice:events.voices().voices())if(voice.active){
            check(!voice.loop&&voice.pitch>=.9f&&voice.pitch<=1.1f,"scuttler source pitch range, no audible run loop");
            check(voice.gain==(voice.clip==EnemyClip::ScuttlerBounce?.5f:1.f),"scuttler source gains");
        }
        // AudioPlayer resets the voice bank when the room epoch changes.
        events.reset();events.observeScuttlers(0,0,2);
        for(const auto& voice:events.voices().voices())check(!voice.active,"retry retires scuttler voices");
    }
    {
        EnemyAudioEvents events;
        events.observeFury(1,0,true,7);
        auto& pool=events.voices();
        check(pool.startLoop(EnemyClip::TabletHum,0x10000u,0),"tablet hum starts alongside the shiny loop");
        for(unsigned i=1;i<AudioVoices::EnemyLoopVoiceCount;++i)
            check(pool.startLoop(EnemyClip::Crawler,100+i,0),"remaining protected slots retain enemy loops");
        const auto humGeneration=pool.voices()[AudioVoices::TabletHumVoice].generation;
        for(unsigned i=0;i<pool.voices().size();++i)if(pool.voices()[i].active&&pool.voices()[i].clip==EnemyClip::ShinyLoop)
            check(audioVoiceChannel(i)>=12&&audioVoiceChannel(i)<18,"shiny loop stays in shared loop channels");
        check(pool.playAtPitch(EnemyClip::TabletWake,0x10001u,1),"tablet wake coexists with both chest opening layers");
        events.observeFury(1,1,false,7);
        for(const auto& voice:pool.voices())if(voice.active)
            check(voice.clip!=EnemyClip::ShinyLoop,"pickup stops the shiny loop independently");
        check(pool.voices()[AudioVoices::TabletHumVoice].active&&
              pool.voices()[AudioVoices::TabletHumVoice].generation==humGeneration&&
              audioVoiceChannel(AudioVoices::TabletHumVoice)==1,"pickup preserves the tablet hum generation and channel");
        for(auto clip:{EnemyClip::ChestOpen,EnemyClip::ChestBreak,EnemyClip::ShinyLoop,EnemyClip::ShinyPickup,EnemyClip::TabletHum,EnemyClip::TabletWake})
            check(pool.counters()[static_cast<unsigned>(clip)].started==1,"every merged clip dispatches once without stealing");
        events.observeFury(0,0,false,8);
        check(pool.voices()[AudioVoices::TabletHumVoice].active,"Fury epoch change does not stop tablet ownership");
        events.reset();
        for(const auto& voice:pool.voices())check(!voice.active,"room reset clears both merged features");
        events.observeFury(1,0,true,9);
        check(pool.startLoop(EnemyClip::TabletHum,0x10000u,0),"retry restarts tablet and shiny playback together");
        check(pool.counters()[static_cast<unsigned>(EnemyClip::ChestOpen)].started==2,"retry resets Fury serial snapshot");
    }
    {
        EnemyAudioEvents events;
        events.observeHeroDeath(false,1);events.observeHeroDeath(true,1);
        for(int i=0;i<120;++i)events.observeHeroDeath(true,1);
        for(auto clip:{EnemyClip::HeroDeath,EnemyClip::HeroDeathDamage,EnemyClip::HeroDeathDetails})
            check(events.voices().counters()[static_cast<unsigned>(clip)].started==1,"original hero death sound layers dispatch once");
        events.reset();events.observeHeroDeath(false,2);events.observeHeroDeath(true,2);
        for(auto clip:{EnemyClip::HeroDeath,EnemyClip::HeroDeathDamage,EnemyClip::HeroDeathDetails})
            check(events.voices().counters()[static_cast<unsigned>(clip)].started==2,"retry restarts all three death cues in shared voices");
    }
    std::remove(path);
    {
        EnemyAudioEvents events;auto& pool=events.voices();
        const auto active=[&](){unsigned n=0;for(const auto& v:pool.voices())n+=v.active;return n;};
        events.observeFloor(0,1);events.observeFloor(1,1);
        check(pool.counters()[unsigned(EnemyClip::FloorHit)].started==1,"first accepted floor hit plays original barrel cue");
        events.observeFloor(1,1);events.observeFloor(2,1);events.observeFloor(3,1);
        check(pool.counters()[unsigned(EnemyClip::FloorHit)].started==3&&
              pool.counters()[unsigned(EnemyClip::GreatDoorBreak)].started==1,"third floor hit layers source break sound once");
        events.observeFloor(3,2);
        check(pool.counters()[unsigned(EnemyClip::FloorHit)].started==3,"saved broken floor does not replay source hit");
        events.reset();
        events.observeCollapse(false,false,1);check(active()==0,"fresh collapse has no cue");
        events.observeCollapse(true,false,1);check(active()==1,"Crumble plays one source cue");
        events.observeCollapse(true,true,1);check(active()==4,"Break plays all three source layers");
        events.observeCollapse(true,true,1);check(active()==4,"collapse cues do not repeat");
        pool.reset();events.observeCollapse(false,true,2);
        check(active()==0,"persisted collapse does not replay on retry");
        events.reset();events.observeCollapse(true,false,2);
        check(active()==1,"explicit reset clears collapse edge state in the same epoch");
        for(const auto& v:pool.voices())if(v.active)check(v.pitch==1&&v.gain==1,"collapse source pitch and gain stay one");
    }
    {
        EnemyAudioEvents events;std::array<unsigned,2> cues{};
        events.observeSecrets(cues,1);
        const auto count=[&](){unsigned n=0;for(const auto& v:events.voices().voices())n+=v.active&&v.clip==EnemyClip::SecretDiscovered;return n;};
        check(count()==0,"fresh secret regions are silent");
        cues[0]=1;events.observeSecrets(cues,1);check(count()==1,"first secret discovery plays");
        events.observeSecrets(cues,1);check(count()==1,"stay does not replay discovery");
        cues[1]=1;events.observeSecrets(cues,1);check(count()==2,"second secret owns an independent cue");
        events.observeSecrets({},2);check(count()==0,"saved reload clears old voices without discovery");
        events.observeSecrets({},2);check(count()==0,"saved traversal stays silent");
    }
    {
        EnemyAudioEvents events;std::array<std::uint32_t,4> discoveries{};
        const auto count=[&](){unsigned n=0;for(const auto& v:events.voices().voices())n+=v.active&&v.clip==EnemyClip::SecretDiscovered;return n;};
        events.observeRoomMasks(discoveries,1);check(!count(),"unactivated room masks are silent");
        discoveries[0]=0x80000001u;discoveries[3]=0x80000000u;
        events.observeRoomMasks(discoveries,1);
        check(count()==3,"simultaneous source discoveries include bits31 and127 independently");
        for(const auto& v:events.voices().voices())if(v.active)
            check(v.pitch==1&&v.gain==1,"source discovery uses authored pitch and gain one");
        events.observeRoomMasks(discoveries,1);check(count()==3,"source stays do not redispatch discovery voices");
        events.observeSecrets({1,0},1);check(count()==4,"tutorial observer preserves room-mask voices in either call order");
        events.observeRoomMasks({},2);check(count()==1,"room epoch cancels only the old room-mask discovery owners");
        events.observeSecrets({},2);check(!count(),"saved room reload clears discovery voices without replay");
        events.observeRoomMasks({},2);check(!count(),"saved mask traversal stays silent");
        events.reset();events.observeRoomMasks(discoveries,2);check(count()==3,"explicit reset clears mask observation in the same epoch");
    }
    if(argc>1)for(const char* name:{"S75_Opening_Sting-08","break_wall_after_tutorial_area","secret_discovered_temp","hero_death_extra_details"}){
        const auto path=std::string(argv[1])+"/sfx-enemy-"+name+".wav";
        PcmSound original;WindPcmStream stream;
        check(original.load(path.c_str())&&stream.openWave(path.c_str()),"native opening sting opens in both backends");
        std::vector<std::int16_t> chunk(8192),decoded;unsigned frames=0;
        do{
            check(stream.readOnce(chunk.data(),chunk.size()*2,frames),"native opening sting chunk reads");
            decoded.insert(decoded.end(),chunk.begin(),chunk.begin()+frames*2);
        }while(frames);
        check(decoded==original.samples&&stream.wraps()==0,"streamed opening audio is sample-identical to the resident backend");
    }
    if(argc>1)for(const char* name:{"jump","softLanding","hardLanding","takeHit","footStepsRun","normalSlash","alternateSlash","upSlash","downSlash","wallSlash"})
    {const auto file=std::string(argv[1])+"/sfx-"+name+".wav";check(pcm.load(file.c_str())&&!pcm.samples.empty(),name);
     if(std::strstr(name,"Slash"))check(pcm.samples.size()/static_cast<float>(pcm.channels*pcm.rate)<2*tuning::quickAttackCooldown,"shipping slash tails fit two hardware slots");}
    {
        EnemyAudioEvents events;
        auto count=[&](){return events.voices().counters()[static_cast<unsigned>(EnemyClip::HeroDash)].dispatched;};
        events.observeHeroDash(false,1);check(count()==0,"idle hero emits no dash");
        events.observeHeroDash(true,1);events.observeHeroDash(true,1);
        check(count()==1,"accepted dash emits exactly one cue across rendered frames");
        for(const auto& voice:events.voices().voices())if(voice.active)
            check(voice.gain==centeredAudioGain(1)&&voice.pitch==1,"dash retains source volume and centered mono panning");
        events.observeHeroDash(false,1);events.observeHeroDash(true,1);
        check(count()==2,"a later accepted dash emits a fresh cue");
        events.reset();events.observeHeroDash(false,2);
        for(const auto& voice:events.voices().voices())check(!voice.active,"retry clears dash tails");
        const auto beforeReset=count();
        events.reset();events.observeHeroDash(true,2);check(count()==beforeReset+1,"reset restores dash edge in same epoch");
    }
    {
        EnemyAudioEvents events;
        auto count=[&](){return events.voices().counters()[unsigned(EnemyClip::TownLeverHit)].dispatched;};
        const auto nearMix=townLeverAudioMix(0,0,38.1f),farMix=townLeverAudioMix(0,0,48);
        check(std::abs(nearMix.gain-centeredAudioGain(1))<1e-6f&&nearMix.pan==0,
              "Town source curve retains full power inside its first key");
        check(farMix.gain==0&&farMix.pan==0,"Town source custom rolloff clamps silent after its last key");
        check(townLeverAudioMix(10,0,38.1f).pan>0&&townLeverAudioMix(-10,0,38.1f).pan<0,
              "Town source spatial playback preserves left and right placement");
        events.observeTownLever(0,1);check(count()==0,"restored lever pose is silent");
        events.observeTownLever(1,1);events.observeTownLever(1,1);
        check(count()==1,"accepted Town nail hit dispatches the lever cue once");
        for(const auto& voice:events.voices().voices())if(voice.active)
            check(voice.clip==EnemyClip::TownLeverHit&&voice.pitch==1&&voice.gain==centeredAudioGain(1),
                  "Town lever keeps source unity pitch and centered native mono");
        events.observeTownLever(0,2);check(count()==1,"room reload cannot replay a persisted lever sound");
        for(const auto& voice:events.voices().voices())check(!voice.active,"room reload clears the previous lever tail");
        events.observeTownLever(1,2);check(count()==2,"a different accepted lever hit remains audible");
        events.reset();events.observeTownLever(1,2);check(count()==3,"audio reset clears its lever snapshot");
    }
    std::printf("audio: %u assertions passed\n",assertions);
}
