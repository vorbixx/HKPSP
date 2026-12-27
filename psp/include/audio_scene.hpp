#pragma once
#include "world_city_crest_audio.hpp"
#include "world_shaman_audio.hpp"
#include "world_stag_audio.hpp"
#include "world_city_toll.hpp"
#include "world_city_lift.hpp"
#include "world_city_transport.hpp"
#include "world_key_doors.hpp"
#include "platform.hpp"
#include "audio_channels.hpp"
#include "wind_audio.hpp"
#include "room_audio.hpp"
#include "scene_enemies.hpp"
#include "fsm_audio.hpp"
#include <cstdio>
#include <string>
#include <vector>

namespace hk3ds {class TutorialSession;class RoomFsms;struct Hero;}
namespace hkpsp {
struct PlacedGroup {
    unsigned owner,slot;
    float pitch;
    bool loop,started=false,selected=false,moving=false;
    float left=0,right=0;
    unsigned index=hk3ds::AudioVoices::VoiceCount,generation=0;
};
inline void selectPlacedLoops(std::vector<PlacedGroup>& groups,unsigned available){
    std::array<PlacedGroup*,hk3ds::AudioVoices::EnemyLoopVoiceCount> best{};
    for(auto& group:groups){
        group.selected=false;
        if(!group.loop||group.left+group.right<=0)continue;
        auto* candidate=&group;
        for(unsigned rank=0;rank<available&&candidate;++rank){
            auto*& current=best[rank];
            if(!current||candidate->left+candidate->right>current->left+current->right)
                std::swap(candidate,current);
        }
    }
    for(auto* group:best)if(group)group->selected=true;
}
inline std::uint64_t placedElapsed(unsigned start,unsigned frame){
    return std::uint64_t(frame)*audioRate/30-std::uint64_t(start)*audioRate/30;
}
class AudioScene final:public hk3ds::FsmAudio {
public:
    AudioScene(Platform& platform,bool diagnostic);
    ~AudioScene()override;
    // hk3ds::FsmAudio: the original PlayMaker audio actions (room clips of scenes/<Scene>/room-audio.bin).
    bool play(hk3ds::FsmAudioClip clip,std::uint32_t owner,float volume,float pitch,bool loop,bool oneShot,
              float x,float y,bool positional,const hk3ds::AudioRolloff* rolloff=nullptr)override;
    void stop(std::uint32_t owner)override;
    bool playing(std::uint32_t owner)override;
    bool snapshot(hk3ds::FsmAudioClip snapshot,float seconds)override;
    bool musicCue(hk3ds::FsmAudioClip cue,float delay,float transition)override;
    void volumes(unsigned music,unsigned sound,unsigned master){device_->volumes(music,sound,master);}
    void leaveScene(){device_->leaveScene();}
    void update(const hk3ds::TutorialSession& game,unsigned frame);
    void finish();
private:
    // Outlive the FILEs, including constructor failure and unfinished captures.
    using EvidenceBuffers=std::array<std::array<char,4096>,2>;
    static_assert(sizeof(EvidenceBuffers)<=8192,"Audio evidence buffer budget");
    std::unique_ptr<EvidenceBuffers> evidenceBuffers_;
    using Log=std::unique_ptr<FILE,decltype(&std::fclose)>;
    Log gameplay_{nullptr,&std::fclose},states_{nullptr,&std::fclose};
    unsigned stateRows_=0;
    void capture(const hk3ds::TutorialSession& game,unsigned frame);
    std::unique_ptr<AudioDevice> device_;
    hk3ds::EnemyAudioEvents events_;
    hk3ds::CityCrestAudio cityCrest_;
    hk3ds::ShamanPillarAudio shamanPillar_;
    hk3ds::StagLeverAudio stagLever_;
    std::array<unsigned,4> stagCues_{};
    hk3ds::CityLiftToll::Phase cityTollPhase_{};
    hk3ds::CityLiftLowering::Phase cityLiftPhase_{};
    hk3ds::CityLiftTransport::Phase cityTransportPhase_{};
    hk3ds::JijiKeyDoor::Phase jijiPhase_{};
    bool jijiDirtPlayed_=false;
    unsigned routeTollPurchase_=0;
    unsigned bossHit_=0,bossImpact_=0,bossPhase_=0;
    std::uint32_t uumuuSerial_=0;
    RoomAudio room_;
    hk3ds::FootstepAudioSlot footstep_;
    bool walking_=false;  // the footstep channel plays the walk clip (ForceFootstepSound Walk)
    unsigned footstepFrame_=0;
    hk3ds::SlashAudioSlots slashes_;
    std::array<unsigned,hk3ds::AudioVoices::VoiceCount> generations_{};
    std::array<std::array<unsigned,3>,41> grass_{};
    std::array<unsigned,27> contacts_{};
    std::array<unsigned,2> tinks_{};
    std::array<std::uint32_t,hk3ds::SceneEnemies::movementCapacity> movement_{};
    std::array<std::uint32_t,hk3ds::SceneEnemies::movementCapacity> movementPlays_{};
    bool observed_=false,ground_=false,jumping_=false;
    unsigned decor_=0,plant_=0,epoch_=0,abilityFlash_=0;
    hk3ds::RoomAudioSerial nail_,spirit_;
    // HeroController movement sounds: edges of the hero state, wall-slide clip timer.
    std::uint32_t moveEpoch_=0;bool slide_=false,slidePlaying_=false,wallLock_=false,doubleJump_=false,shadeDash_=false;float slideTimer_=0;
    int health_=5;
    // FSM room clips: device slots fsmFirst.. hold this room's clips once reloadRoomClips succeeded.
    struct RoomClip {std::string asset;std::uint32_t pathId=0;};
    struct PlacedSource {
        unsigned owner,slot;
        float x,y,z,volume,pitch;
        hk3ds::AudioRolloff rolloff;
        bool loop;
        unsigned group;
        std::size_t motionIndex;
    };
    std::vector<PlacedSource> placed_;
    struct DirectSource { unsigned owner; float volume; hk3ds::AudioRolloff rolloff; };
    std::vector<DirectSource> direct_;
    std::vector<PlacedGroup> groups_;
    unsigned placedStart_=~0u;
    void mixPlaced(unsigned frame,const hk3ds::RoomFsms& room);
    Platform* platform_=nullptr;
    std::vector<RoomClip> roomClips_;std::vector<std::string> roomPaths_;
    std::string roomScene_;bool roomReady_=false;unsigned fsmMisses_=0,fsmDropped_=0,fsmPlays_=0,fsmSnapshots_=0,fsmSilent_=0;
    unsigned surface_=0; // SceneManager.environmentType of the current scene (footstep clip).
    float cameraX_=0,cameraY_=0; // Last presented camera: FSM sounds start during the next simulation step.
    void loadRoomClips(const char* scene,const hk3ds::RoomFsms& room);
    bool footstepPlaying(unsigned frame)const;
    // forced: HeroController.ForceFootstepSound (0 None, 1 Walk, 2 Run) from the room FSMs.
    void hero(const hk3ds::Hero& hero,unsigned frame,unsigned forced,unsigned epoch);
    void play(unsigned clip,unsigned frame,float pitch=1);
    void worldObjects(const hk3ds::TutorialSession& game);
    void enemies(const hk3ds::TutorialSession& game,unsigned frame);
};
}
