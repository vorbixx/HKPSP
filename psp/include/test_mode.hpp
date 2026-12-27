#pragma once
namespace hkpsp {
// test-mode.cfg third token "restore=save": restore tutorial.sav in capture mode, so a staged save can
// start a capture in its room (original | PSP comparisons; user 2026-11-18 "compare before merging").
// Shipped play (no test-mode.cfg) is unaffected.
inline bool captureRestoresSave=false;
inline bool testStartSave=false;  // start=save: the run starts from data/test-start.sav
enum class CaptureEvent { None, Break, Damage, Cast };
inline CaptureEvent captureEvent=CaptureEvent::None;
inline bool captureEventThisFrame=false;
// test-mode.cfg token "music_cue=<asset>:<path id>": at frame testMusicCueFrame the room audio applies that MusicCue
// through the same path as a room FSM ApplyMusicCue (AudioScene::musicCue). It skips the FSM trigger itself, which
// only a real walk-in checks (Room_Queen Music Region). Empty asset: no forced cue.
inline char testMusicCueAsset[48]{};
inline unsigned testMusicCuePath=0;
constexpr unsigned testMusicCueFrame=60;
// test-mode.cfg token "pcm_dump=<seconds>": the mixer's output from the first test frame, 32 kHz stereo PCM16, to
// out/mix.pcm, at most pcmDumpMaxSeconds (a long run cannot fill the card). 0: no dump.
inline unsigned pcmDumpSeconds=0;
// test-mode.cfg token "cue_alloc_fail": the next music cue slot allocation fails as on a full PSP-1000 heap, so the
// skip path (area keeps its music, fsm-music-cue-skipped in audio-states.log) can be checked. Cleared once used.
inline bool testCueAllocFail=false;
constexpr unsigned pcmDumpMaxSeconds=60;
}
