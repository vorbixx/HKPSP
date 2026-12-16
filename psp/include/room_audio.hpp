#pragma once
#include "wind_audio.hpp"
#include "audio_channels.hpp"
#include "psp_audio.hpp"
#include "platform.hpp"
#include "physics.hpp"
#include <string>
#include <vector>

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
    // ApplyMusicCue (room FSMs): AudioManager.ApplyMusicCue with applySnapshot false, from the cue table
    // (rooms/music-cues, tools/psp/export_music_cues.py). False for a cue the table does not have.
    bool fsmMusicCue(const char* asset,std::uint32_t pathId,float delay,float transition);
    // Actors mixer (3804) Master as a gain on the shared actor voice pool (Off 3876: -80 dB).
    float actorsGain() const{return actors_.gain(0);}
    // Stream channels the FSM music cue playing or waiting needs (stream rings in a silent area).
    // Stream rings the current FSM cue needs beyond the ones the area music it stopped handed back (0 while a cue only
    // waits for its delay): the area atmosphere keeps its rings, so only the difference is allocated (bug 28).
    unsigned cueStreams() const;
    // The scene's audio area: sceneAudioId, plus every room whose SceneManager names the Greenpath music cue and
    // atmosphere (cue table version 3), not only the ten rooms sceneAudioId lists.
    hk3ds::SceneAudioId area(const char* scene) const;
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
    // The music mixer's seven groups (Master, Main, Sub, Main Alt, Action, Tension, Extra) relative to Normal 3855,
    // for the cue channels; the area mix keeps music_ (Master, Main, Sub).
    FsmLayer musicGroups_;
    struct Cue { char asset[48]; std::uint32_t path; std::array<std::uint16_t,audioCueChannels> stem; };
    std::vector<Cue> cues_;
    std::vector<std::string> cueStems_;  // data path of each stem (cue bank entry or area stream)
    // SceneManager music of the scenes whose cue the table carries (version 3): on scene entry, in an area without a
    // hand-made profile, the scene's music snapshot and AudioManager.ApplyMusicCue(cue, 0, transition, true).
    struct SceneMusic { char name[40]; int cue; std::uint32_t snapshot; float transition; std::uint32_t atmos; char atmosAsset[24]; };
    std::vector<SceneMusic> sceneMusic_;
    const SceneMusic* sceneMusic(const char* scene) const;
    int fsmCue_=-1,pendingCue_=-1;          // FSM cue playing / waiting (cue table index); -1: the area's own music
    unsigned cueDelayFrames_=0,cueStage_=0,cueEpoch_=~0u;  // stage 0 idle, 1 waiting delay, 2 reopening streams
    std::array<bool,audioCueChannels> cueReady_{};
    void loadCues(Platform& platform,AudioDevice& device);
    void updateCue(AudioDevice& device);
    float cueGain(unsigned channel)const;
    void stopAreaMusic(AudioDevice& device);
    unsigned cueFreed_=0;
    unsigned cueSettle_=0;
    unsigned cueDrop_=0;   // frames until the ended cue's slot prefixes are freed (dropCueStreams)
    unsigned cueSkips_=0;  // cues skipped for lack of memory (audio-states.log)
    void skipCue(AudioDevice& device);
public:
    unsigned cueSkips()const{return cueSkips_;}
private:  // frames left before the cue plays: the stopped area streams go idle and hand back rings  // area music streams the current cue stopped (their rings serve the cue)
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
    hk3ds::WindCue cue_;
    hk3ds::SceneAudioId area_=hk3ds::SceneAudioId::Silent;
    hk3ds::SceneAudioId requestedMusic_=hk3ds::SceneAudioId::Silent;
    hk3ds::SceneAudioId activeMusic_=hk3ds::SceneAudioId::Silent;
    unsigned musicDelayFrames_=0;
    bool musicPending_=false;
    struct AudioRegion {
        float left,bottom,right,top;
        unsigned kind,environment;
        std::uint32_t enterSnapshot,exitSnapshot,enterCue,exitCue;
        float enterTransition,exitTransition;
        bool inside=false;
    };
    std::array<unsigned,hk3ds::WindCue::ChannelCount> playing_{{~0u,~0u,~0u}};
    Platform* platform_=nullptr;
    std::string regionScene_;
    std::vector<AudioRegion> regions_;
    void loadRegions(const char* scene);
public:
    // Returns the active EnviroRegion type, or ~0u when the scene has no matching region.
    unsigned environment(const char* scene,hk3ds::Rect hero);
};
}
