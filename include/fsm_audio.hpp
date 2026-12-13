#pragma once
// Sound of the original PlayMaker audio actions (AudioPlayerOneShot(Single), AudioPlaySimple, AudioPlay,
// AudioPlayRandom, AudioStop, SetAudioPitch, SetAudioVolume, FadeAudio) run by the FSM runtime.
// The FSM runtime resolves the action's parameters and calls this interface; the platform plays the clip.
// Clips are named exactly as the FSM tables carry them: the asset file and the AudioClip path id
// ({go, asset} in room-fsms.bin, knight-fsms.bin and global-fsms.bin). A clip the platform did not admit
// for this room plays nothing; play() reports it so the caller can count it.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hk3ds {

// AudioSource 3D settings: rolloffMode 2 (custom) curve over distance / MaxDistance, and spatial blend 1 (full 3D).
// Unity evaluates the curve as a Hermite spline between keys and clamps outside them. The listener is the camera
// (tk2dCamera, z -38.1), so the distance includes that depth.
struct AudioRolloff {
    float maxDistance = 50;
    unsigned keys = 0;
    float time[4]{}, value[4]{}, inSlope[4]{}, outSlope[4]{};
    float minDistance = 1, spatialBlend = 1;
    unsigned mode = 2;
    float gain(float dx, float dy, float depth = 38.1f) const {
        return gainAtDistance(std::sqrt(dx * dx + dy * dy + depth * depth));
    }
    float gainAtDistance(float distance) const {
        if (spatialBlend <= 0 || maxDistance <= 0) return 1;
        const float blend = std::min(spatialBlend, 1.f);
        return 1 - blend + blend * attenuation(distance);
    }
    float attenuation(float distance) const {
        if (mode != 2) {
            if (distance <= minDistance || maxDistance <= minDistance) return 1;
            distance = std::min(distance, maxDistance);
            return mode == 0 ? minDistance / distance : (maxDistance - distance) / (maxDistance - minDistance);
        }
        if (!keys) return 1;
        const float t = distance / maxDistance;
        if (t <= time[0]) return std::clamp(value[0], 0.f, 1.f);
        for (unsigned i = 0; i + 1 < keys; ++i) {
            if (t > time[i + 1]) continue;
            const float span = time[i + 1] - time[i], u = (t - time[i]) / span, u2 = u * u, u3 = u2 * u;
            const float v = (2 * u3 - 3 * u2 + 1) * value[i] + (u3 - 2 * u2 + u) * span * outSlope[i] +
                            (-2 * u3 + 3 * u2) * value[i + 1] + (u3 - u2) * span * inSlope[i + 1];
            return std::clamp(v, 0.f, 1.f);
        }
        return std::clamp(value[keys - 1], 0.f, 1.f);
    }
};

// The Audio Player prefabs that AudioPlayerOneShot(Single) spawns all share this curve (resources.assets
// AudioSources 13919/13920/13924/13925: MinDistance 39, MaxDistance 50, keys (0.78, 1) and (0.941, 0)). Only
// "Audio Player Actor" (GameObject 4126, AudioSource 13920) has spatial blend 1; the 2D, UI and NoDestroy players
// have spatial blend 0: no rolloff and no pan.
inline constexpr std::uint32_t audioPlayerActor = 4126;
inline const AudioRolloff audioPlayerActorRolloff{50.f, 2u, {0.78f, 0.94117647f}, {1.f, 0.f}, {0.f, -9.596051f},
                                                  {-4.545454f, -9.596051f}};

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
    // rolloff: the playing AudioSource's distance curve (nullptr: none known, full volume as before).
    // oneShot=true: PlayOneShot, does not replace the owner's current clip; loop applies to Play only.
    virtual bool play(FsmAudioClip clip, std::uint32_t owner, float volume, float pitch, bool loop, bool oneShot,
                      float x, float y, bool positional, const AudioRolloff* rolloff = nullptr) { (void)clip;
        (void)owner; (void)volume; (void)pitch; (void)loop; (void)oneShot; (void)x; (void)y; (void)positional;
        (void)rolloff; return false; }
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
