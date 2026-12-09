#pragma once
// Sound of the original PlayMaker audio actions (AudioPlayerOneShot(Single), AudioPlaySimple, AudioPlay,
// AudioPlayRandom, AudioStop, SetAudioPitch, SetAudioVolume, FadeAudio) run by the FSM runtime.
// The FSM runtime resolves the action's parameters and calls this interface; the platform plays the clip.
// Clips are named exactly as the FSM tables carry them: the asset file and the AudioClip path id
// ({go, asset} in room-fsms.bin, knight-fsms.bin and global-fsms.bin). A clip the platform did not admit
// for this room plays nothing; play() reports it so the caller can count it.
#include <cstdint>

namespace hk3ds {

struct FsmAudioClip {
    const char* asset = nullptr;   // "sharedassets6.assets", "resources.assets"...
    std::uint32_t pathId = 0;
    bool valid() const { return asset && *asset && pathId; }
};

class FsmAudio {
public:
    virtual ~FsmAudio() = default;
    // owner: the GameObject whose AudioSource plays (one voice per owner, as an AudioSource).
    // x, y: world position of the owner for stereo placement; positional=false for 2D sources.
    // oneShot=true: PlayOneShot, does not replace the owner's current clip; loop applies to Play only.
    virtual bool play(FsmAudioClip clip, std::uint32_t owner, float volume, float pitch, bool loop, bool oneShot,
                      float x, float y, bool positional) { (void)clip; (void)owner; (void)volume; (void)pitch;
        (void)loop; (void)oneShot; (void)x; (void)y; (void)positional; return false; }
    virtual void stop(std::uint32_t owner) { (void)owner; }
    // AudioSource.isPlaying of the owner's source (AudioPlayInState plays only when it is not).
    virtual bool playing(std::uint32_t owner) { (void)owner; return false; }
    virtual void setPitch(std::uint32_t owner, float pitch) { (void)owner; (void)pitch; }
    virtual void setVolume(std::uint32_t owner, float volume) { (void)owner; (void)volume; }
    // FadeAudio: volume of the owner's source moves linearly to target over seconds.
    virtual void fade(std::uint32_t owner, float target, float seconds) { (void)owner; (void)target; (void)seconds; }
    // TransitionToAudioSnapshot: AudioMixerSnapshot.TransitionTo(seconds). snapshot = the snapshot object's
    // {asset, path id}, the same key as clips ({"resources.assets", 3876}); false when it is not in the platform's table.
    virtual bool snapshot(FsmAudioClip snapshot, float seconds) { (void)snapshot; (void)seconds; return false; }
    // ApplyMusicCue: AudioManager.ApplyMusicCue(cue, delay, transition, applySnapshot false). cue = the MusicCue
    // object's {asset, path id}; false when the platform's cue table does not have it.
    virtual bool musicCue(FsmAudioClip cue, float delay, float transition) { (void)cue; (void)delay; (void)transition; return false; }
};

// The platform installs its implementation once audio is ready; until then (and on hosts without audio)
// a silent default is returned, so the FSM runtime can always call fsmAudio().
inline FsmAudio*& fsmAudioSlot() { static FsmAudio* installed = nullptr; return installed; }
inline FsmAudio& fsmAudio() {
    static FsmAudio silent;
    FsmAudio* installed = fsmAudioSlot();
    return installed ? *installed : silent;
}
// Snapshot transitions made before the platform installs its audio (the first room's FSMs run while the game loads,
// before the PSP AudioScene exists: Crossroads_01's Music Control Start was lost) are kept, last 8, and applied at
// once on install: the mixer state they set is already due.
struct FsmPendingSnapshot { FsmAudioClip snapshot; };
inline unsigned& fsmPendingSnapshotCount() { static unsigned n = 0; return n; }
inline FsmPendingSnapshot* fsmPendingSnapshotQueue() { static FsmPendingSnapshot q[8]; return q; }
// TransitionToAudioSnapshot from the FSM runtime: the installed platform, or the queue above (true: accepted).
inline bool fsmSnapshot(FsmAudioClip snapshot, float seconds) {
    if (FsmAudio* a = fsmAudioSlot()) return a->snapshot(snapshot, seconds);
    if (!snapshot.valid()) return false;
    auto* q = fsmPendingSnapshotQueue(); auto& n = fsmPendingSnapshotCount();
    if (n == 8) { for (unsigned i = 1; i < 8; ++i) q[i - 1] = q[i]; --n; }
    q[n++] = {snapshot};
    return true;
}
inline void setFsmAudio(FsmAudio* audio) {
    fsmAudioSlot() = audio;
    if (!audio) return;
    auto* q = fsmPendingSnapshotQueue(); auto& n = fsmPendingSnapshotCount();
    for (unsigned i = 0; i < n; ++i) audio->snapshot(q[i].snapshot, 0);
    n = 0;
}

}  // namespace hk3ds
