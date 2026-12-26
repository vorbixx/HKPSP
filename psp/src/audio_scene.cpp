#include "audio_scene.hpp"
#include "tutorial.hpp"
#include "hero_tuning.hpp"
#include "audio_gameplay_state.hpp"
#ifdef __PSP__
#include "../include/memory_report.hpp"
#include "../include/test_mode.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace hkpsp {
using namespace hk3ds;
static_assert(audioTensionVoice==ndspChannelCount&&audioCaveNoisesVoice==ndspChannelCount+1&&
              audioRainIndoorVoice==ndspChannelCount+2&&audioRainOutdoorVoice==ndspChannelCount+3&&
              audioActionVoice==ndspChannelCount+4&&audioSurfaceWindVoice==ndspChannelCount+5&&
              audioSurfaceGateVoice==ndspChannelCount+6&&audioCueVoice==ndspChannelCount+7&&
              audioVoiceCount==audioCueVoice+audioCueChannels&&audioChannelLayoutValid(),
              "Preserve shared voices and reserve PSP music and atmosphere voices");
namespace {
constexpr unsigned enemyId(EnemyClip clip){return 32+unsigned(clip);}
// Room-local FSM clip slots between the resident cue catalog and the room streams (240..).
constexpr unsigned fsmFirst=170,fsmCount=70,fsmBanks=4;
struct SceneEnvironment {const char* scene;unsigned type;};
constexpr SceneEnvironment sceneEnvironments[]={
#define SCENE_ENVIRONMENT(scene,type) {scene,type},
#include "scene_environment.inc"
#undef SCENE_ENVIRONMENT
};
unsigned sceneEnvironment(const char* scene){
    for(const auto& e:sceneEnvironments)if(!std::strcmp(e.scene,scene))return e.type;
    return 0;
}
// checkEnvironment: 1 grass, 2 bone, 4 metal, 6 water, 7 grass (3 Spa uses the water clip); else stone (hero clip 4).
unsigned runFootstepClip(unsigned surface){
    switch(surface){
    case 1: case 7: return enemyId(EnemyClip::HeroRunGrass);
    case 2: return enemyId(EnemyClip::HeroRunBones);
    case 4: return enemyId(EnemyClip::HeroRunMetal);
    case 3: case 6: return enemyId(EnemyClip::HeroRunWater);
    default: return 4;
    }
}
static_assert(enemyId(EnemyClip::Count)<=fsmFirst&&fsmFirst+fsmCount<=240,"FSM clip slots overlap");
// FSM AudioSource owners are GameObject ids; keep them apart from the pool's fixed cue owners.
constexpr std::uint32_t fsmOwner(std::uint32_t go){return go|0x40000000u;}
struct ClipHeads {unsigned catalog,room;};
// User 2026-12-05: a PSP-1000 (whole heap, in use + largest free block, ~17 MB) keeps 125 ms heads and 60 ms for
// FSM room clips; a PSP-2000/3000 (~50 MB) keeps 250 ms everywhere. Host builds keep 125 ms.
ClipHeads clipHeads(){
#ifdef __PSP__
    static const bool small=memory_report::heapUsedBytes()+memory_report::largestFreeBlock()<std::size_t(32)<<20;
    return small?ClipHeads{audioHeadFrames,audioShortHeadFrames}:ClipHeads{audioWideHeadFrames,audioWideHeadFrames};
#else
    return {audioHeadFrames,audioHeadFrames};
#endif
}
constexpr unsigned uumuuOwner=1024;
constexpr unsigned uumuuFirst=unsigned(EnemyClip::UumuuZapAntic);
static_assert(unsigned(EnemyClip::UumuuExplode)-uumuuFirst==unsigned(UumuuSound::Explode));
// Same branches as src/audio_player.cpp:292-297.
FightAudio fightAudio(const CrossroadsBoss& boss){
    if(boss.kind!=CrossroadsBossKind::FalseKnight)return FightAudio::None;
    if(boss.phase==BossPhase::Defeated)return FightAudio::Defeated;
    return boss.phase==BossPhase::Dormant?FightAudio::None:FightAudio::FalseKnight;
}
}
AudioScene::AudioScene(Platform& platform,bool diagnostic):device_(makeAudio(platform.audioOutput(),diagnostic)){
    device_->clipHead(clipHeads().catalog);
    for(unsigned i=0;i<12;++i)device_->load(i,platform.path("audio-h"+std::to_string(i)+".pcm"));
#define AUDIO_ASSET(key,name) device_->load(enemyId(EnemyClip::key),platform.path("audio-" #key ".pcm"));
#include "audio_assets.inc"
#undef AUDIO_ASSET
    room_.load(platform,*device_);
    for(unsigned i=5;i<=9;++i){const auto& c=device_->clip(i);
        if(double(c.frames)/(audioRate*c.pitch)>=2*tuning::quickAttackCooldown)throw std::runtime_error("Audio slash reservation invalid");
    }
    // Stream voices never consume effect tails. Derive hero/decor needs from
    // admitted metadata; keep every shared enemy voice capable of long cues.
    std::uint32_t tails=0;
    for(unsigned i=0;i<hk3ds::AudioVoices::VoiceCount;++i)tails|=1u<<audioVoiceChannel(i);
    for(unsigned i=0;i<12;++i)if(device_->clip(i).tail()){
        if(i>=5&&i<=9)tails|=(1u<<slashFirstChannel)|(1u<<(slashFirstChannel+1));
        else tails|=1u<<((i==1||i==4)?footstepChannel:i);
    }
    device_->tailVoices(tails);
    {   // tools/psp/export_fsm_audio.py banks: rooms/fsm-audio-<n>/audio.pak (asset_path.hpp allows rooms/<dir>/<file>),
        // admitted before the workers start.
        std::vector<std::string> banks;
        for(unsigned n=0;n<fsmBanks;++n){const auto bank=platform.path("rooms/fsm-audio-"+std::to_string(n)+"/audio.pak");
            if(FILE* f=std::fopen(bank.c_str(),"rb")){std::fclose(f);banks.push_back(bank);}}
        device_->reserveRoomClips(fsmFirst,fsmCount,banks,clipHeads().room);
    }
    platform_=&platform;
    device_->start();
    if(diagnostic){
        gameplay_.reset(std::fopen((platform.audioOutput()+"/audio-gameplay.csv").c_str(),"w"));
        states_.reset(std::fopen((platform.audioOutput()+"/audio-states.log").c_str(),"w"));
        if(!gameplay_||!states_)throw std::runtime_error("Audio gameplay evidence open");
        // PSP stdio otherwise allocates a large filesystem-sized buffer per log.
        // Keep diagnostics buffered without charging those implicit buffers to the game heap.
        evidenceBuffers_=std::make_unique<EvidenceBuffers>();
        if(std::setvbuf(gameplay_.get(),(*evidenceBuffers_)[0].data(),_IOFBF,(*evidenceBuffers_)[0].size())||
           std::setvbuf(states_.get(),(*evidenceBuffers_)[1].data(),_IOFBF,(*evidenceBuffers_)[1].size()))
            throw std::runtime_error("Audio evidence buffering");
        std::fprintf(gameplay_.get(),"frame,actor,audioGround,audioJumping,audioDash,heroControl,hp,audioAttack,audioSlash,decorBreaks,audioDecorPitch,audioPlantSerial,audioPlantPitch,audioEpoch\n");
    }
    // Installed last: snapshots the first room's FSMs queued while loading replay here, into the evidence log too.
    hk3ds::setFsmAudio(this);
}
void AudioScene::capture(const TutorialSession& t,unsigned frame){
    if(!gameplay_)return;
    // Reuse the 3DS expectation clock: one-based 60 Hz ticks. PSP presents
    // committed gameplay every two ticks; no synthetic intermediate states.
    const unsigned tick=2*frame+1;const auto& h=t.simulation.hero;
    const unsigned slash=h.nail.wall?9:h.nail.direction==Strike::Up?7:h.nail.direction==Strike::Down?8:h.nail.alternate?6:5;
    if(std::fprintf(gameplay_.get(),"%u,%u,%u,%u,%u,%u,%d,%u,%u,%u,%.9g,%u,%.9g,%u\n",
        tick,unsigned(h.actor),unsigned(h.contacts.ground),unsigned(h.jumping),unsigned(h.dashing),unsigned(h.controlEnabled),
        h.vitals.health,unsigned(h.nail.serial),slash,t.decorEffects.decorSoundSerial(),double(t.decorEffects.soundPitch()),
        t.decorEffects.plantSoundSerial(),double(t.decorEffects.plantSoundPitch()),t.audioEpoch)<0)
        throw std::runtime_error("Audio gameplay evidence write");
    captureAudioGameplay(tick,t,[&](const AudioGameplayState& state){
        if(!state.write(states_.get()))throw std::runtime_error("Audio source evidence write");
        ++stateRows_;
    });
}
void AudioScene::finish(){
    device_->finish();
    if(states_){
        if(std::fprintf(states_.get(),"# fsm-audio plays=%u snapshots=%u misses=%u silent=%u\n",fsmPlays_,fsmSnapshots_,fsmMisses_,fsmSilent_)<0||
           std::fprintf(states_.get(),"# audio-state-v1 rows=%u dropped=0\n",stateRows_)<0||
           std::fflush(states_.get())||std::fflush(gameplay_.get()))throw std::runtime_error("Audio evidence incomplete");
        states_.reset();gameplay_.reset();
    }
}
// Mirror src/audio_player.cpp:557-611: shared source slots, hero edge detection.
bool AudioScene::footstepPlaying(unsigned frame)const{
    // Frozen original sfx-softLanding.wav: 8197/44100 s; sfx-footStepsRun.wav:
    // 97600/48000 s. Resampled PCM lengths are playback storage, not source
    // lifetimes (65067/32000 would postpone the 61-frame running restart).
    const auto elapsed=std::uint64_t(frame-footstepFrame_);
    if(footstep_.clip()==1)return elapsed*44100<8197u*30;
    // Source lifetimes of the selected surface clip (frames/rate of the original decode).
    if(footstep_.clip()==4){
        if(surface_==2)return elapsed*44100<89965u*30;
        if(surface_==3||surface_==6)return elapsed*44100<90205u*30;
        return elapsed*48000<97600u*30;
    }
    return false;
}
void AudioScene::play(unsigned clip,unsigned frame,float pitch){
    unsigned voice=clip;
    const auto& c=device_->clip(clip);
    if(clip==1||clip==4){
        if(pitch!=1||c.pitch!=1)throw std::runtime_error("Original footstep pitch changed");
        if(!footstep_.select(clip,footstepPlaying(frame)))throw std::runtime_error("Audio footstep collision");
        footstepFrame_=frame;voice=footstepChannel;
    }
    if(clip>=5&&clip<=9){
        const auto slot=slashes_.select(clip,{{device_->active(5),device_->active(6)}});
        if(slot==SlashAudioSlots::Invalid)throw std::runtime_error("Audio slash collision");
        voice=slashFirstChannel+slot;
    }
    const unsigned id=clip==4?runFootstepClip(surface_):clip;
    device_->play(voice,id,false,centeredAudioGain(device_->clip(id).channels),pitch);
}
void AudioScene::hero(const Hero& h,unsigned frame,unsigned forced,unsigned epoch){
    const bool nailEvent=nail_.observe(epoch,h.nail.serial);
    if(observed_){
        const bool running=h.actor==Actor::Running&&!h.dashing&&h.controlEnabled;
        // HeroController.Update: outside its own running branch the hero plays FOOTSTEPS_RUN while ForceFootstepSound is
        // Run (landing does not stop it), FOOTSTEPS_WALK while it is Walk, and neither for None.
        const bool forcedRun=!running&&forced==2,forcedWalk=!running&&forced==1;
        if(walking_&&!forcedWalk){device_->stop(footstepChannel);walking_=false;}
        const bool landed=h.contacts.ground&&!ground_;
        if(footstep_.shouldStop(running||forcedRun,landed&&!forcedRun)){device_->stop(footstepChannel);footstep_.reset();}
        if(h.jumping&&!jumping_)play(0,frame);
        if(landed)play(h.actor==Actor::HardLanding?2:1,frame);
        if(h.vitals.health<health_&&h.actor!=Actor::Dead)play(3,frame);
        if(nailEvent)play(h.nail.wall?9:h.nail.direction==Strike::Up?7:h.nail.direction==Strike::Down?8:h.nail.alternate?6:5,frame);
        if((running||forcedRun)&&!footstepPlaying(frame))play(4,frame);
        if(forcedWalk){
            // StopSound(FOOTSTEPS_RUN), then PlaySound(FOOTSTEPS_WALK): HeroAudioController starts it when neither the walk
            // nor softLanding is playing. checkEnvironment: Spa (3) and water (6) walk with the water run clip.
            if(footstep_.clip()==4){device_->stop(footstepChannel);footstep_.reset();}
            const bool soft=footstep_.clip()==1&&footstepPlaying(frame);
            if(!soft&&(!walking_||!device_->active(footstepChannel))){
                const unsigned id=surface_==3||surface_==6?enemyId(EnemyClip::HeroRunWater):enemyId(EnemyClip::HeroWalk);
                device_->play(footstepChannel,id,false,centeredAudioGain(device_->clip(id).channels),1);
                walking_=true;
            }
        }
    }
    ground_=h.contacts.ground;jumping_=h.jumping;health_=h.vitals.health;observed_=true;
}
void AudioScene::worldObjects(const TutorialSession& t){
    auto& pool=events_.voices();
    const auto& camera=t.flow.camera;
    events_.observeTownLever(t.townLift.hitSerial(),t.audioEpoch);
    if(t.townLift.bound()){
        const auto position=t.townLift.soundPosition();
        pool.updateOwnerMix(316,townLeverAudioMix(position.x-camera.x,position.y-camera.y,t.townLift.soundDepth()+38.1f));
    }
    cityCrest_.observe(t.cityCrest.sounds(),t.cityCrest.bound(),t.audioEpoch,pool);
    if(t.cityCrest.bound()){
        const auto& position=t.cityCrest.data().soundPosition;
        cityCrest_.mix(pool,position[0]-camera.x,position[1]-camera.y,position[2]+38.1f,t.cityCrest.y());
    }
    shamanPillar_.observe(t.shamanPillar.sounds(),t.shamanPillar.bound(),t.audioEpoch,pool);
    if(t.shamanPillar.bound()){
        for(unsigned index=0;index<3;++index){
            const auto& position=t.shamanPillar.bank().draws[index?1:0].values;
            pool.updateOwnerMix(ShamanPillarAudio::owner+index,
                townLeverAudioMix(position[2]-camera.x,position[5]-camera.y,position[6]+38.1f));
        }
    }
    stagLever_.observe(t.stagLever.sounds(),t.stagLever.bound(),t.audioEpoch,pool);
    stagLever_.mix(pool,t.stagLever,{camera.x,camera.y});
    const auto& stag=t.resting;
    if(stag.bellSerial>stagCues_[0])pool.playAtPitch(EnemyClip::StagBell,207,1);
    if(stag.arrivalSerial>stagCues_[1]||stag.departSerial>stagCues_[2])pool.playAtPitch(EnemyClip::StagArrive,208,1);
    if(stag.voiceSerial>stagCues_[3])pool.playAtPitch(EnemyClip::StagVoice,209,1);
    stagCues_={stag.bellSerial,stag.arrivalSerial,stag.departSerial,stag.voiceSerial};
    using Toll=CityLiftToll::Phase;
    using Lift=CityLiftLowering::Phase;
    using Travel=CityLiftTransport::Phase;
    using Jiji=JijiKeyDoor::Phase;
    const auto toll=t.cityToll.phase();
    const auto lift=t.cityLift.phase();
    const auto travel=t.cityTransport.phase();
    const auto jiji=t.jijiDoor.phase();
    if(toll==Toll::PaidWait&&toll!=cityTollPhase_)
        pool.playAtPitch(EnemyClip::CityTollActivate,320,1);
    const auto& routeToll=t.routeTolls;
    if((routeToll.kind==2||routeToll.kind==3)&&routeToll.purchaseSerial>routeTollPurchase_)
        pool.playAtPitch(EnemyClip::CityTollActivate,320,1);
    routeTollPurchase_=routeToll.purchaseSerial;
    if(lift!=cityLiftPhase_&&lift==Lift::Delay)
        pool.playAtPitch(EnemyClip::CityLiftActivate,321,1);
    if(travel!=cityTransportPhase_&&(travel==Travel::Departing||travel==Travel::Arriving))
        pool.playAtPitch(EnemyClip::CityLiftActivate,321,1);
    if(travel!=cityTransportPhase_&&travel==Travel::Closing)
        pool.playAtPitch(EnemyClip::CityLiftClose,322,1);
    if((lift!=cityLiftPhase_&&lift==Lift::Landing)||(travel!=cityTransportPhase_&&travel==Travel::Landing))
        pool.playAtPitch(EnemyClip::CityLiftArrive,323,1);
    if((cityLiftPhase_==Lift::Landing&&lift==Lift::Open)||
       (cityTransportPhase_==Travel::Landing&&travel==Travel::Idle))
        pool.playAtPitch(EnemyClip::CityLiftOpen,324,1);
    if(jiji!=jijiPhase_){
        jijiDirtPlayed_=false;
        if(jiji==Jiji::Activate)pool.playAtPitch(EnemyClip::JijiKeyTurn,325,1);
        if(jiji==Jiji::Antic)pool.playAtPitch(EnemyClip::JijiOpenAntic,326,1);
        if(jiji==Jiji::SlamEnd)pool.playAtPitch(EnemyClip::JijiOpenSlamEnd,327,1);
    }
    if(jiji==Jiji::SlamEnd&&!jijiDirtPlayed_&&t.jijiDoor.slamEndElapsed()>=.65f){
        pool.playAtPitch(EnemyClip::PlatformDirtFall1,328,1);
        jijiDirtPlayed_=true;
    }
    cityTollPhase_=toll;cityLiftPhase_=lift;cityTransportPhase_=travel;jijiPhase_=jiji;
}
// Completion precedes
// dispatch, and the shared AudioVoices implementation owns every steal decision.
void AudioScene::enemies(const TutorialSession& t,unsigned frame){
    auto& pool=events_.voices();
    if(epoch_!=t.audioEpoch){
        for(unsigned i=0;i<generations_.size();++i)device_->stop(audioVoiceChannel(i));
        generations_={};events_.reset();grass_={};contacts_={};tinks_={};movement_={};movementPlays_={};abilityFlash_=0;epoch_=t.audioEpoch;
        cityTollPhase_={};cityLiftPhase_={};cityTransportPhase_={};jijiPhase_={};
        jijiDirtPlayed_=false;
        routeTollPurchase_=0;
        placedStart_=~0u;
        for(auto& group:groups_){group.started=false;group.index=AudioVoices::VoiceCount;}
        bossHit_=bossImpact_=bossPhase_=0;
        uumuuSerial_=0;
    }
    for(unsigned i=0;i<generations_.size();++i){const auto& logical=pool.voices()[i];
        if(generations_[i]&&logical.active&&!logical.loop&&!device_->active(audioVoiceChannel(i)))pool.finish(i,generations_[i]);
    }
    if(!t.sceneActive()){
        events_.observeFury(t.furyChest.openSerial(),t.furyChest.pickupSerial(),
            t.furyChest.pickup()==FuryPickupPhase::Idle||t.furyChest.pickup()==FuryPickupPhase::Lowering,t.audioEpoch,t.furyChest.tinkSerial());
        const auto& shiny=t.furyChest.draws()[unsigned(FuryPart::Shiny)];const auto pos=t.furyChest.shinyPosition();
        pool.updateLoopMix(37,shinyLoopMix(pos.x-t.flow.camera.x,pos.y-t.flow.camera.y,shiny.depth+38.1f));
        events_.observeTablets(t.roomAmbient,t.audioEpoch,t.flow.camera.x,t.flow.camera.y);
        events_.observeInitialFall(t.initialFall,t.audioEpoch);
        events_.observeSecrets(t.secretCues,t.audioEpoch);
        events_.observeFloor(t.floorHits,t.audioEpoch);
        events_.observeCollapse(t.flow.crumbling(),t.flow.progress.collapsed,t.audioEpoch);
        events_.observeGreatDoor(t.greatDoor,t.audioEpoch);
        pool.updateOwnerMix(33,linearSpatialMix(190.48000015f-t.flow.camera.x,68.42000008f-t.flow.camera.y,38.71f,39,50));
    }
    events_.observeRoomMasks(t.roomMasks.discoveries(),t.audioEpoch);
    worldObjects(t);
    const auto& boss=t.crossroadsBoss;
    if(boss.active()){
        const bool knight=boss.kind==CrossroadsBossKind::FalseKnight;
        if(boss.hitSerial!=bossHit_)
            pool.play(knight?(boss.phase==BossPhase::Stagger?EnemyClip::KnightHead:EnemyClip::KnightArmour):EnemyClip::EnemyDamage,200,boss.hitSerial);
        if(boss.impactSerial!=bossImpact_)
            pool.play(knight?EnemyClip::KnightSlam:EnemyClip::GreatDoorHit1,201,boss.impactSerial);
        if(boss.phaseSerial!=bossPhase_){
            auto cue=EnemyClip::Count;
            if(boss.phase==BossPhase::Dying)cue=knight?EnemyClip::KnightDeath:EnemyClip::EnemyDeathSword;
            else if(knight){
                switch(boss.phase){
                case BossPhase::Jump:cue=EnemyClip::KnightJump;break;
                case BossPhase::Stagger:cue=EnemyClip::KnightStagger;break;
                case BossPhase::Rage:cue=EnemyClip::KnightRage;break;
                case BossPhase::Slam:cue=EnemyClip::KnightSwing;break;
                default:break;
                }
            }
            if(cue!=EnemyClip::Count)pool.play(cue,202,boss.phaseSerial);
        }
        bossHit_=boss.hitSerial;bossImpact_=boss.impactSerial;bossPhase_=boss.phaseSerial;
    }else bossHit_=bossImpact_=bossPhase_=0;
    if(t.uumuu.active()){
        const auto& history=t.uumuu.audio();
        if(history.serial<uumuuSerial_)uumuuSerial_=0;
        if(history.serial-uumuuSerial_>UumuuAudioEvents::capacity)
            uumuuSerial_=history.serial-UumuuAudioEvents::capacity;
        while(uumuuSerial_!=history.serial){
            const auto serial=++uumuuSerial_;
            const auto& event=history.events[serial%UumuuAudioEvents::capacity];
            if(event.serial!=serial)continue;
            const auto clip=static_cast<EnemyClip>(uumuuFirst+unsigned(event.sound));
            const unsigned owner=uumuuOwner+serial%UumuuAudioEvents::capacity;
            pool.playAtPitch(clip,owner,event.pitch);
            pool.updateOwnerMix(owner,linearSpatialMix(event.position.x-t.flow.camera.x,
                event.position.y-t.flow.camera.y,38.1f,39,50,event.volume));
        }
    }else if(uumuuSerial_){
        for(unsigned offset=0;offset<UumuuAudioEvents::capacity;++offset)pool.stopOwner(uumuuOwner+offset);
        uumuuSerial_=0;
    }
    events_.observeSceneWalls(t.sceneWalls.cues(),t.audioEpoch);
    if(!t.sceneActive()){
        const auto cocoon=t.healthCocoon.visual();
        events_.observeCocoon(t.healthCocoon.moveSerial(),t.healthCocoon.breakSerial(),t.audioEpoch,
            cocoon.position.x-t.flow.camera.x,cocoon.position.y-t.flow.camera.y,cocoon.depth);
        events_.observeScuttlers(t.healthScuttlers.bounceSerial(),t.healthScuttlers.deathSerial(),t.audioEpoch);
    }
    for(unsigned i=0;i<t.stalactiteCount;++i)events_.observeStalactite(t.stalactites[i],i,t.audioEpoch,t.flow.camera.x,t.flow.camera.y);
    events_.observeShade(t.shade,t.audioEpoch);
    pool.updateLoopMix(39,shadeLoopMix(t.shade.position.x-t.flow.camera.x,t.shade.position.y-t.flow.camera.y));
    events_.observeHeroDeath(t.death.active(),t.audioEpoch);
    events_.observeHeroDash(t.simulation.hero.dashing,t.audioEpoch);
    {const auto& h=t.simulation.hero;
        if(moveEpoch_!=t.audioEpoch){moveEpoch_=t.audioEpoch;slide_=slidePlaying_=false;slideTimer_=0;
            wallLock_=h.wallLocked;doubleJump_=h.doubleJumping;shadeDash_=h.shadeDashing;}
        // HeroController.Update: the mantis claw clip once per wall slide; the wall-slide clip after
        // WALLSLIDE_CLIP_DELAY (.1 s, c1-20602), stopped as soon as the slide ends. One call per 30 Hz frame.
        if(h.wallSliding){
            if(!slide_)pool.playAtPitch(EnemyClip::HeroMantisClaw,220,1);
            if(!slidePlaying_){if(slideTimer_<=.1f)slideTimer_+=1.f/30;
                else{slideTimer_=0;pool.playAtPitch(EnemyClip::HeroWallSlide,221,1);slidePlaying_=true;}}
        }else{if(slidePlaying_)pool.stopOwner(221);slidePlaying_=false;slideTimer_=0;}
        slide_=h.wallSliding;
        // DoWallJump: HeroSounds.WALLJUMP (Hero::startWallJump is the only setter of wallLocked).
        if(h.wallLocked&&!wallLock_)pool.playAtPitch(EnemyClip::HeroWallJump,222,1);
        wallLock_=h.wallLocked;
        // DoDoubleJump: doubleJumpClip (hero_wings).
        if(h.doubleJumping&&!doubleJump_)pool.playAtPitch(EnemyClip::HeroWings,223,1);
        doubleJump_=h.doubleJumping;
        // HeroDash: shadowDashClip, or sharpShadowClip with charm 16 equipped.
        if(h.shadeDashing&&!shadeDash_)
            pool.playAtPitch(h.charms.sharpShadow?EnemyClip::HeroSharpShadow:EnemyClip::HeroShadeDash,224,1);
        shadeDash_=h.shadeDashing;}
    if(spirit_.observe(t.audioEpoch,t.simulation.hero.spellSerial))pool.playAtPitch(EnemyClip::SpiritCast,205,1);
    if(abilityFlash_!=t.abilityPickup.flashSerial){
        abilityFlash_=t.abilityPickup.flashSerial;pool.playAtPitch(EnemyClip::ShinyPickup,206,1);
    }
    events_.observeConditional(t.conditionalEvents,t.audioEpoch);
    events_.beginActorFrame();
    for(unsigned i=0;i<t.crawlerCount;++i){const auto& a=t.crawlers[i];events_.observe({i+1,a.active(),a.alive(),true,false,a.injurySerial,a.killSerial,0,0,
        a.position.x-t.flow.camera.x,a.position.y-t.flow.camera.y,t.crawlerAudioDepth(i)});}
    for(unsigned i=0;i<t.buzzerCount;++i){const auto& a=t.buzzers[i];
        const bool chase=a.state==BuzzerState::ChaseInSight||a.state==BuzzerState::ChaseOutOfSight;
        events_.observe({17+i,true,a.alive(),false,chase,a.injurySerial,a.killSerial,a.startleSerial,a.corpseSplatSerial,
            a.position.x-t.flow.camera.x,a.position.y-t.flow.camera.y,t.buzzerAudioDepth(i)});}
    events_.endActorFrame(true);
    for(unsigned i=0;i<movement_.size();++i){
        const auto source=t.sceneEnemies.movementAudio(i);
        const unsigned owner=512+i;
        if(source.serial!=movement_[i]||source.playSerial!=movementPlays_[i]){
            pool.stopOwner(owner);movement_[i]=source.serial;movementPlays_[i]=source.playSerial;
        }
        if(source.serial){
            // Idempotent for an admitted owner; retry if the bounded pool was full.
            pool.startLoop(source.clip,owner,0);
            pool.updatePitch(owner,source.pitch);
            pool.updateLoopMix(owner,enemyLoopMix(source.clip,
                source.position.x-t.flow.camera.x,source.position.y-t.flow.camera.y,source.depth,source.profile));
        }
    }
    t.grass.dispatchAudio(pool,grass_,t.flow.camera);t.contactEffects.dispatchAudio(pool,contacts_,t.flow.camera);
    t.nailInteractions.dispatchAudio(pool,tinks_,t.flow.camera);
    // The shared pool is the original Actors mixer (3804): an FSM snapshot's Master (Off 3876) scales it.
    if(roomReady_)mixPlaced(frame,t.roomFsms);
    const float actors=room_.actorsGain();
    for(unsigned i=0;i<generations_.size();++i){const auto& logical=pool.voices()[i];const auto voice=audioVoiceChannel(i);
        if(!logical.active){if(generations_[i])device_->stop(voice);generations_[i]=0;continue;}
        // Custom sources are FSM room clips (sourceId = slot + 1, AudioScene::play).
        if(logical.sourceId&&(!roomReady_||logical.sourceId>roomPaths_.size())){pool.voices()[i].active=false;
            if(generations_[i]){device_->stop(voice);}
            generations_[i]=0;continue;}
        if(generations_[i]!=logical.generation){
            device_->play(voice,logical.sourceId?fsmFirst+logical.sourceId-1:enemyId(logical.clip),
                          logical.loop,logical.gain*actors,logical.pitch,logical.pan);
            if(logical.sourceId)for(const auto& group:groups_)
                if(group.index==i&&group.generation==logical.generation){
                    device_->advanceStart(voice,placedElapsed(placedStart_,frame));break;
                }
            generations_[i]=logical.generation;
            const auto owner=logical.owner;
#ifndef __PSP__
            if(states_&&std::getenv("HKPSP_SURVEY_AUDIO"))
                std::fprintf(states_.get(),"# start frame=%u voice=%u owner=%u clip=%u source=%u gain=%.6f\n",
                    frame,voice,unsigned(owner),unsigned(logical.clip),unsigned(logical.sourceId),double(logical.gain));
#endif
            if(states_&&owner>=uumuuOwner&&owner<uumuuOwner+UumuuAudioEvents::capacity&&
                std::fprintf(states_.get(),"# uumuu-audio frame=%u epoch=%u clip=%u owner=%u gain=%.9g pitch=%.9g pan=%.9g\n",
                    frame,epoch_,unsigned(logical.clip),unsigned(owner),logical.gain,logical.pitch,logical.pan)<0)
                throw std::runtime_error("Uumuu audio evidence write");
            if(states_&&owner>=200&&owner<=202&&
                std::fprintf(states_.get(),"# boss-audio frame=%u epoch=%u clip=%u owner=%u gain=%.9g\n",
                    frame,t.audioEpoch,unsigned(logical.clip),unsigned(owner),double(logical.gain))<0)
                throw std::runtime_error("Boss audio evidence write");
            if(states_&&(CityCrestAudio::owns(owner)||(owner>=ShamanPillarAudio::owner&&owner<ShamanPillarAudio::owner+3)||
                owner==StagLeverAudio::owner||owner==StagLeverAudio::owner+1||owner==316||(owner>=207&&owner<=209)||
                (owner>=320&&owner<=328))&&
                std::fprintf(states_.get(),"# world-audio frame=%u epoch=%u clip=%u owner=%u loop=%u gain=%.9g\n",
                    frame,t.audioEpoch,unsigned(logical.clip),unsigned(owner),unsigned(logical.loop),double(logical.gain))<0)
                throw std::runtime_error("World audio evidence write");
        }
        else device_->volumePan(voice,logical.gain*actors,logical.pan,logical.pitch);
    }
}
// main.cpp:1425,1452,1966,2375-2386: load, scene selection, volumes, then
// hero/decor/plant/enemy observations once per presented committed game frame.
void AudioScene::update(const TutorialSession& game,unsigned frame){
    // test-mode.cfg music_cue (diagnostic builds only): the cue through the FSM path, without its FSM trigger.
#ifdef __PSP__  // test_mode.hpp is PSP-only; the host replay build has no test-mode.cfg
    if(states_&&hkpsp::testMusicCueAsset[0]&&frame==hkpsp::testMusicCueFrame)
        musicCue({hkpsp::testMusicCueAsset,hkpsp::testMusicCuePath},0,0);
#endif
    capture(game,frame);
    const unsigned regionSurface=room_.environment(game.sceneName(),bodyBounds(game.simulation.hero.position));
    surface_=regionSurface==~0u?sceneEnvironment(game.sceneName()):regionSurface;
    hero(game.simulation.hero,frame,game.forcedFootstep,game.audioEpoch);
    const auto decor=game.decorEffects.decorSoundSerial(),plant=game.decorEffects.plantSoundSerial();
    if(decor>decor_)play(10,frame,game.decorEffects.soundPitch());
    if(!decor&&decor_)device_->stop(10);
    decor_=decor;
    if(plant>plant_)play(11,frame,game.decorEffects.plantSoundPitch());
    if(!plant&&plant_)device_->stop(11);
    plant_=plant;
    {   // Stream rings only while the room's area plays streams (Deepnest_Spider_Town: none, ~0.5 MB back for its
        // room FSMs on PSP-1000; Crossroads: 8 at once).
        const auto& profile=hk3ds::sceneAudioProfile(room_.area(game.sceneName()));
        bool streams=false;for(const auto* f:profile.files)streams=streams||f;
        // An FSM music cue (ApplyMusicCue) replaces the area music: as many rings as its channels in a silent area.
        // An FSM music cue (ApplyMusicCue) replaces the area music: it reuses the rings the area music it stopped hands
        // back and adds only the rest (bug 28: no 384 KB of new rings mid-room on the PSP-1000).
        device_->streamRings((streams?8u:0u)+room_.cueStreams());
    }
    const unsigned skipsBefore=room_.cueSkips();
    room_.update(*device_,game.sceneName(),game.audioEpoch,game.flow.transition?game.flow.transition->scene:nullptr,
                 bodyBounds(game.simulation.hero.position),fightAudio(game.crossroadsBoss));
    // A music cue skipped for lack of memory (slot prefix or stream rings): the area kept its music.
    if(states_&&room_.cueSkips()!=skipsBefore&&std::fprintf(states_.get(),"# fsm-music-cue-skipped epoch=%u frame=%u reason=memory\n",
        game.audioEpoch,frame)<0)throw std::runtime_error("FSM music cue evidence write");
    cameraX_=game.flow.camera.x;cameraY_=game.flow.camera.y;
    if(roomScene_!=game.sceneName()){roomScene_=game.sceneName();roomReady_=false;loadRoomClips(game.sceneName(),game.roomFsms);}
    // Returns false while a voice still plays an old room clip; it stops them, the next frame reloads.
    if(!roomReady_)roomReady_=device_->reloadRoomClips(roomPaths_);
    enemies(game,frame);
    device_->frame(frame);
}
AudioScene::~AudioScene(){if(&hk3ds::fsmAudio()==this)hk3ds::setFsmAudio(nullptr);}
void AudioScene::loadRoomClips(const char* scene,const RoomFsms& room){
    // HRA1 (tools/psp/export_fsm_audio.py): <4s I> magic, count; count x <40s I I> asset, path id, clip index.
    roomClips_.clear();roomPaths_.clear();placed_.clear();groups_.clear();placedStart_=~0u;
    FILE* f=std::fopen(platform_->path(std::string("scenes/")+scene+"/room-audio.bin").c_str(),"rb");
    if(!f)return;
    unsigned char header[8]{};unsigned count=0;
    if(std::fread(header,1,8,f)==8&&!std::memcmp(header,"HRA1",4))std::memcpy(&count,header+4,4);
    for(unsigned i=0;i<count;++i){
        unsigned char record[48]{};if(std::fread(record,1,48,f)!=48)break;
        if(roomClips_.size()>=fsmCount){++fsmDropped_;continue;}
        record[39]=0;std::uint32_t pathId=0,index=0;std::memcpy(&pathId,record+40,4);std::memcpy(&index,record+44,4);
        char leaf[48];std::snprintf(leaf,sizeof leaf,"rooms/fsm-audio-%u/f%04u.pcm",unsigned(index/256),unsigned(index));
        roomClips_.push_back({reinterpret_cast<const char*>(record),pathId});roomPaths_.push_back(platform_->path(leaf));
    }
    if(std::fread(header,1,8,f)==8&&!std::memcmp(header,"HRS2",4)){
        std::memcpy(&count,header+4,4);
        for(unsigned row=0;row<count;++row){
            PlacedSource source{};
            float values[8];unsigned char flags[4];
            if(std::fread(&source.owner,4,1,f)!=1||std::fread(&source.slot,4,1,f)!=1||
               std::fread(values,4,8,f)!=8||std::fread(flags,1,4,f)!=4||flags[2]>4)break;
            source.x=values[0];source.y=values[1];source.z=values[2];source.volume=values[3];source.pitch=values[4];
            auto& curve=source.rolloff;
            curve.minDistance=values[5];curve.maxDistance=values[6];curve.spatialBlend=values[7];
            source.loop=flags[0]!=0;curve.mode=flags[1];curve.keys=flags[2];
            float keys[16];
            if(std::fread(keys,16,curve.keys,f)!=curve.keys)break;
            for(unsigned key=0;key<curve.keys;++key){
                curve.time[key]=keys[4*key];curve.value[key]=keys[4*key+1];
                curve.inSlope[key]=keys[4*key+2];curve.outSlope[key]=keys[4*key+3];
            }
            if(source.slot>=roomClips_.size())continue;
            source.motionIndex=room.centipedeAudioIndex(source.owner);
            float x=source.x,y=source.y,volume=source.volume;
            const bool moving=room.centipedeAudio(source.motionIndex,source.owner,x,y,volume,source.pitch);
            const auto match=std::find_if(groups_.begin(),groups_.end(),[&](const PlacedGroup& other){
                return !moving&&!other.moving&&other.slot==source.slot&&other.pitch==source.pitch&&other.loop==source.loop;});
            source.group=unsigned(match-groups_.begin());
            if(match==groups_.end()){
                groups_.push_back({source.owner,source.slot,source.pitch,source.loop});
                groups_.back().moving=moving;
            }
            placed_.push_back(source);
        }
    }
    std::fclose(f);
}
void AudioScene::mixPlaced(unsigned frame,const RoomFsms& room){
    auto& pool=events_.voices();
    if(groups_.empty())return;
    if(placedStart_==~0u)placedStart_=frame;
    unsigned available=0;
    for(unsigned index=0;index<AudioVoices::EnemyLoopVoiceCount;++index)
        if(!pool.voices()[index].active)++available;
    for(auto& group:groups_){
        group.left=group.right=0;
        if(group.index==AudioVoices::VoiceCount)continue;
        const auto& voice=pool.voices()[group.index];
        if(!voice.active||voice.generation!=group.generation)group.index=AudioVoices::VoiceCount;
        else if(group.loop)++available;
    }
    for(const auto& source:placed_){
        float x=source.x,y=source.y,volume=source.volume,pitch=source.pitch;
        const bool moving=room.centipedeAudio(source.motionIndex,source.owner,x,y,volume,pitch);
        const float dx=x-cameraX_,dy=y-cameraY_,depth=source.z+38.1f;
        const float distance=std::sqrt(dx*dx+dy*dy+depth*depth);
        const float gain=volume*source.rolloff.gainAtDistance(distance);
#ifndef __PSP__
        if(states_&&frame==placedStart_&&std::getenv("HKPSP_SURVEY_AUDIO"))
            std::fprintf(states_.get(),"# awake frame=%u owner=%u path=%u volume=%.6f blend=%.6f min=%.3f max=%.3f distance=%.3f gain=%.6f\n",
                frame,source.owner,unsigned(roomClips_[source.slot].pathId),volume,source.rolloff.spatialBlend,
                source.rolloff.minDistance,source.rolloff.maxDistance,distance,gain);
#endif
        const float direction=distance>0?std::clamp(dx/distance,-1.f,1.f)*source.rolloff.spatialBlend:0;
        const float left=std::sqrt(1-direction),right=std::sqrt(1+direction);
        const float pan=(right-left)/(right+left);
        auto& group=groups_[source.group];
        if(moving)group.pitch=pitch;
        group.left+=gain*(1-pan);group.right+=gain*(1+pan);
        if(states_&&frame%5==0&&std::fprintf(states_.get(),"# placed-source frame=%u owner=%u path=%u loop=%u distance=%.5f gain=%.9g\n",
            frame,source.owner,unsigned(roomClips_[source.slot].pathId),unsigned(source.loop),distance,gain)<0)
            throw std::runtime_error("Placed source evidence write");
    }
    selectPlacedLoops(groups_,available);
    for(auto& group:groups_)if(group.loop&&!group.selected&&group.index!=AudioVoices::VoiceCount){
        pool.voices()[group.index].active=false;group.index=AudioVoices::VoiceCount;
    }
    for(auto& group:groups_){
        if(group.loop&&!group.selected)continue;
        const float sum=group.left+group.right;
        const auto owner=fsmOwner(group.owner);
        if(!group.loop&&group.started&&group.index==AudioVoices::VoiceCount)continue;
        if(sum<=0){if(group.started)pool.voices()[group.index].gain=0;continue;}
        const float gain=centeredAudioGain(device_->clip(fsmFirst+group.slot).channels,sum*.5f);
        const auto index=group.index!=AudioVoices::VoiceCount?group.index:
            pool.playCustom(group.slot+1,owner,gain,group.pitch,group.loop);
        if(index==AudioVoices::VoiceCount)continue;
        auto& voice=pool.voices()[index];voice.gain=gain;voice.pan=(group.right-group.left)/sum;
        group.index=unsigned(index);group.generation=voice.generation;
        if(states_&&(!group.started||frame%5==0)&&std::fprintf(states_.get(),"# placed-voice frame=%u voice=%u path=%u loop=%u gain=%.9g\n",
            frame,unsigned(index),unsigned(roomClips_[group.slot].pathId),unsigned(group.loop),gain)<0)
            throw std::runtime_error("Placed voice evidence write");
        group.started=true;
    }
}
bool AudioScene::play(hk3ds::FsmAudioClip clip,std::uint32_t owner,float volume,float pitch,bool loop,bool oneShot,
                      float x,float y,bool positional,const hk3ds::AudioRolloff* rolloff){
    // One-shots on the shared pool (custom sources); Play with loop (an AudioSource's own looping clip) takes a loop
    // voice. Positional sources pan with
    // the enemies' approximation (src/audio.cpp sourceSpatialMix: equal power, horizontal direction cosine,
    // camera depth 38.1). With a known rolloff (the Audio Player Actor of AudioPlayerOneShot) the gain follows its
    // distance curve from the camera when the voice starts; sources without one keep the action volume [A: the
    // gain is not updated while the camera moves during the clip].
    ++fsmPlays_;
    if(!roomReady_||!clip.valid()){++fsmMisses_;return false;}
    for(unsigned i=0;i<roomClips_.size();++i){
        if(roomClips_[i].pathId!=clip.pathId||roomClips_[i].asset!=clip.asset)continue;
        const auto& c=device_->clip(fsmFirst+i);
        if(!c.frames||!std::isfinite(volume)||volume<0||!std::isfinite(pitch)||pitch<=0)return false;
        auto& pool=events_.voices();
        const bool placed=positional&&std::isfinite(x)&&std::isfinite(y);
        const float distanceGain=placed&&rolloff?rolloff->gain(x-cameraX_,y-cameraY_):1.f;
#ifndef __PSP__
        if(states_&&std::getenv("HKPSP_SURVEY_AUDIO"))
            std::fprintf(states_.get(),"# action room=%s owner=%u path=%u volume=%.6f placed=%u blend=%.6f gain=%.6f\n",
                roomScene_.c_str(),unsigned(owner),unsigned(clip.pathId),volume,unsigned(placed),rolloff?rolloff->spatialBlend:0.f,distanceGain);
#endif
        if(distanceGain<=0){
            ++fsmSilent_;
            if(states_&&std::fprintf(states_.get(),"# fsm-audio-silent epoch=%u owner=%u path=%u x=%.2f y=%.2f camera=%.2f,%.2f\n",
                epoch_,unsigned(owner),unsigned(clip.pathId),double(x),double(y),double(cameraX_),double(cameraY_))<0)
                throw std::runtime_error("FSM audio silent evidence write");
            return true;
        }
        const auto index=pool.playCustom(i+1,fsmOwner(owner),centeredAudioGain(c.channels,std::min(volume,4.f)*distanceGain),
                                         std::min(pitch,4.f),loop&&!oneShot);
        if(index==hk3ds::AudioVoices::VoiceCount)return false;
        if(placed){
            const float dx=x-cameraX_,dy=y-cameraY_,distance=std::sqrt(dx*dx+dy*dy+38.1f*38.1f);
            const float direction=std::clamp(dx/distance,-1.f,1.f);
            const float left=std::sqrt((1-direction)*.5f),right=std::sqrt((1+direction)*.5f);
            pool.voices()[index].pan=(right-left)/(right+left);
        }
        return true;
    }
    ++fsmMisses_;return false;
}
void AudioScene::stop(std::uint32_t owner){events_.voices().stopCustomOwner(fsmOwner(owner));}
bool AudioScene::playing(std::uint32_t owner){return events_.voices().customPlaying(fsmOwner(owner));}
bool AudioScene::musicCue(hk3ds::FsmAudioClip cue,float delay,float transition){
    const bool known=cue.valid()&&room_.fsmMusicCue(cue.asset,cue.pathId,delay,transition);
    if(states_&&std::fprintf(states_.get(),"# fsm-music-cue epoch=%u asset=%s path=%u delay=%.3f transition=%.3f known=%u\n",
        epoch_,cue.valid()?cue.asset:"",unsigned(cue.valid()?cue.pathId:0),double(delay),double(transition),unsigned(known))<0)
        throw std::runtime_error("FSM music cue evidence write");
    return known;
}
// The original mixers and their snapshots all live in resources.assets (tools/psp/export_audio_snapshots.py).
bool AudioScene::snapshot(hk3ds::FsmAudioClip snapshot,float seconds){
    ++fsmSnapshots_;
    const bool known=snapshot.valid()&&!std::strcmp(snapshot.asset,"resources.assets")&&room_.fsmSnapshot(snapshot.pathId,seconds);
    if(states_&&std::fprintf(states_.get(),"# fsm-snapshot epoch=%u path=%u seconds=%.3f known=%u\n",
        epoch_,unsigned(snapshot.valid()?snapshot.pathId:0),double(seconds),unsigned(known))<0)
        throw std::runtime_error("FSM snapshot evidence write");
    if(!known)++fsmMisses_;
    return known;
}
}
