#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace hkpsp {
// Preserve shared voices 0..23; PSP-only area layers use the following slots.
constexpr unsigned audioTensionVoice=24,audioCaveNoisesVoice=25;
constexpr unsigned audioRainIndoorVoice=26,audioRainOutdoorVoice=27;
constexpr unsigned audioActionVoice=28;
constexpr unsigned audioSurfaceWindVoice=29,audioSurfaceGateVoice=30;
// Music cues (room FSM ApplyMusicCue, tools/psp/export_music_cues.py): one voice and one stream slot per MusicCue
// channel (Main, MainAlt, Action, Sub, Tension, Extra), reopened per cue inside the cue bank (reloadCueStream).
constexpr unsigned audioCueVoice=audioSurfaceGateVoice+1,audioCueChannels=6,audioCueClip=256;
constexpr unsigned audioRate=32000,audioVoiceCount=audioCueVoice+audioCueChannels,audioClipCount=audioCueClip+audioCueChannels;
static_assert(audioVoiceCount<64,"AudioDevice tail voice mask capacity");
// Keep an immediate 125 ms head; longer cues use the existing per-voice tail
// cache rather than retaining up to two seconds per clip across room loads.
// 2026-12-03: was 250 ms / 500 ms; the halved heads give the PSP-1000 page pool the slots
// King's Pass needs (29 pages; 22 slots re-read pages from the stick every frame).
constexpr unsigned audioLongFrames=audioRate/4,audioHeadFrames=audioRate/8;
// PSP-1000 FSM room clips (user 2026-12-05): 60 ms heads, worst room Ruins2_03 ~243 KB instead of ~455 KB.
constexpr unsigned audioShortHeadFrames=audioRate*60/1000;
// PSP-2000/3000 (user 2026-12-05 option 1): 250 ms heads, no tail page waits under stick contention.
constexpr unsigned audioWideHeadFrames=audioRate/4;
constexpr unsigned audioTailPageFrames=4096,audioTailPages=3;
constexpr unsigned audioPcmOffset=2048,audioSectorBytes=512;
struct AudioClip {
    unsigned channels=0,frames=0,head=audioHeadFrames;bool stream=false;float gain=1,pitch=1;
    std::string path;std::vector<std::int16_t> pcm;
    unsigned pcmOffset=audioPcmOffset; // Absolute PCM offset in loose HPA1 or shared HPK1.
    // head: resident frames before the tail pages of a clip longer than audioLongFrames, or a stream's
    // retained prefix (<= audioWideHeadFrames).
    void load(const std::string& filename,bool streaming,unsigned head=audioHeadFrames);
    bool tail()const{return !stream&&pcm.size()<std::size_t(frames)*channels;}
};
// The clips of a room (paths rooms/fsm-audio-<bank>/<name>) from the joined bank with one open and one directory
// scan. clips[i] stays empty where that is not possible: AudioClip::load then reports the reason. A clip of `old`
// that the room uses again moves over without a read; the rest of `old` is freed before anything is allocated.
void loadRoomClips(const std::vector<std::string>& paths,AudioClip* clips,std::vector<AudioClip>& old,unsigned head);
// Q16 pitch and stereo coefficients make host/Allegrex accumulation identical.
struct AudioVoice {
    unsigned clip=~0u,generation=0,step=65536;bool loop=false;
    int left=0,right=0;
    std::uint64_t initialPosition=0;
};
using AudioState=std::array<AudioVoice,audioVoiceCount>;
class AudioStream {
public:
    virtual ~AudioStream()=default;
    // Called by the mixer on Play, never on volume-only state updates.
    virtual void restart()=0;
    virtual unsigned read(std::int16_t* stereo,unsigned frames)=0;
};
// One cache per voice: simultaneous instances of a clip have independent phase.
// prepare/page run on the mixer; file reads and page publication run on I/O.
class AudioTail {
public:
    virtual ~AudioTail()=default;
    // loop: the voice restarts at frame 0 after the clip end, so the window wraps to the first pages.
    virtual void prepare(unsigned clip,unsigned frame,bool loop)=0;
    virtual const std::int16_t* page(unsigned page)=0;
};
class AudioMixer {
public:
    explicit AudioMixer(const std::array<AudioClip,audioClipCount>& clips):clips_(clips){}
    void apply(const AudioState& state);
    static void stopSceneVoices(AudioState& state);
    void leaveScene(){stopSceneVoices(state_);}
    void render(std::int16_t* stereo,unsigned frames,AudioStream* const* streams,AudioTail* const* tails=nullptr);
    unsigned clipped=0,peak=0;
private:
    const std::array<AudioClip,audioClipCount>& clips_;
    AudioState state_{};
    std::array<std::uint64_t,audioVoiceCount> position_{};
    std::array<bool,audioVoiceCount> streamRestart_{};
};
}
