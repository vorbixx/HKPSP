#pragma once
#include "wind_audio.hpp"
#include "audio_channels.hpp"
#include "psp_audio.hpp"
#include "platform.hpp"
#include "physics.hpp"

namespace hkpsp {
// Boss music state from the 3DS updateEnemies rule (src/audio_player.cpp:292-297).
enum class FightAudio : unsigned { None, FalseKnight, Defeated };
// Area streams are primed before the device starts; frame commands do no I/O.
class RoomAudio {
public:
    void load(Platform& platform,AudioDevice& device);
    void update(AudioDevice& device,const char* scene,unsigned epoch,const char* destination=nullptr,
                hk3ds::Rect hero={},FightAudio fight=FightAudio::None);
    // TransitionToAudioSnapshot (room FSMs): AudioMixerSnapshot.TransitionTo(seconds) for the snapshots in
    // audio_snapshots.inc (tools/psp/export_audio_snapshots.py); false for any other path id.
    bool fsmSnapshot(std::uint32_t pathId,float seconds);
    // Actors mixer (3804) Master as a gain on the shared actor voice pool (Off 3876: -80 dB).
    float actorsGain() const{return actors_.gain(0);}
private:
    // A snapshot as a layer over the hand-made area mix: per slot the snapshot dB minus the area mix's own level
    // for that group (Normal 3855 for music, the clip-header -60.4 dB for rain), eased over the transition with the
    // target snapshot's curve. Neutral (0 dB everywhere) until a room FSM transitions; a new room resets layers its
    // FSMs did not set on entry (SceneManager reapplies the scene's own snapshots there).
    struct FsmLayer {
        std::array<float,8> db{},start{},target{};std::array<unsigned char,8> curve{};
        unsigned frame=0,frames=0;bool fresh=false;
        void to(const float* target,const unsigned char* curves,unsigned frames);
        void advance();
        void reset(){db={};start={};target={};frame=frames=0;}
        float gain(unsigned slot) const;
    };
    FsmLayer music_,atmos_,actors_;
    unsigned layerEpoch_=~0u;
    enum class Snapshot { Normal, SubArea, Silent };
    void advanceMusicSnapshot();
    void transitionMusicSnapshot(Snapshot snapshot,unsigned frames);
    void requestMusic(hk3ds::SceneAudioId cue,unsigned delay);
    void updateMusic(AudioDevice& device);
    void updateAtmosphere(AudioDevice& device,hk3ds::SceneAudioId area,unsigned epoch,unsigned room,bool caveMuted);
    // resources mixer3805 starts at None3884: all four groups -80 dB.
    std::array<float,4> atmosDb_{{-80,-80,-80,-80}},atmosStartDb_{{-80,-80,-80,-80}};
    unsigned atmosFrame_=15,atmosEpoch_=~0u,atmosRoom_=0;
    bool atmosMuted_=false;
    hk3ds::SceneAudioId atmosArea_=hk3ds::SceneAudioId::Silent;
    std::array<float,2> musicDb_{{-60,-60}},snapshotStartDb_{{-60,-60}};
    unsigned snapshotFrame_=0,snapshotFrames_=0,snapshotDelayFrames_=0;
    unsigned snapshotRoom_=0,snapshotEpoch_=~0u;
    Snapshot snapshot_=Snapshot::Silent;
    bool inTownMusicRegion_=false;
    hk3ds::WindCue cue_;
    hk3ds::SceneAudioId area_=hk3ds::SceneAudioId::Silent;
    hk3ds::SceneAudioId requestedMusic_=hk3ds::SceneAudioId::Silent;
    hk3ds::SceneAudioId activeMusic_=hk3ds::SceneAudioId::Silent;
    unsigned musicDelayFrames_=0;
    bool musicPending_=false;
    std::array<unsigned,hk3ds::WindCue::ChannelCount> playing_{{~0u,~0u,~0u}};
};
}
