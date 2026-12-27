#pragma once
// tk2d clips of room-FSM objects (HFA1, tools/room_fsm_animation.py). HK3DS keeps every scene object live; the PSP
// bakes room art, so the clip a room FSM plays (Tk2dPlayAnimation: Shaman Talk/Turn, Bone Gate Open) is swapped
// frame by frame into the object's baked draw. Objects without a clip play their animator default if it plays
// automatically, like tk2dSpriteAnimator.
#include "room_fsms.hpp"
#include "room_visual.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace hk3ds {
class RoomFsmAnimation {
public:
    struct Clip { char name[32] = {}; float fps = 12; std::uint32_t wrap = 0, loopStart = 0, first = 0, count = 0; };
    struct Entry {
        std::uint32_t owner = 0, authored = 0, defaultClip = 0xffffffffu, firstClip = 0, clips = 0;
        bool autoPlay = false, touchShake = false;
        bool follow = false;         // added at bind: no clips, the baked art only follows a physics body
        int draw = -1, clip = -1;    // bound draw index; clip playing (-1: authored pose)
        std::uint32_t plays = 0;     // RoomFsms::Object::clipPlays seen
        float seconds = 0;
        std::uint32_t frameChanges = 0;  // sprite swaps on the bound draw (what the player sees animate)
        // Authored draw transform and the object's position/scale it was baked at: SetScale/FlipScale (facing)
        // and SetPosition move the baked draw like Unity moves the live object.
        std::array<float, 6> base{}; float x0 = 0, y0 = 0, applied = 1, appliedY = 1, ax = 0, ay = 0;
        // Rotation the object had when baked (r0) and last applied (ar): physics debris turns (Colosseum rocks).
        float r0 = 0, ar = 0, baseZ = 0;
        float invScaleX = 1, invScaleY = 1;
    };
    struct TouchShake {
        std::size_t entry; std::uint32_t trigger;
        bool tk2d;
        std::uint32_t emitter = 0, emit = 0;
        unsigned contacts = 0;
        float remaining = 0;
        std::size_t audio = 0;
    };
    struct TouchAudioChoice { char asset[40]; std::uint32_t path; float weight; };
    struct TouchAudio { std::vector<TouchAudioChoice> choices; float gain, low, high; bool positional; };
    void clear() { entries_.clear(); clips_.clear(); frames_.clear(); touches_.clear(); touchAudio_.clear(); bound_ = false; }
    bool empty() const { return entries_.empty(); }
    // The clip the object's animator plays without a name: Play Automatically, or a play call with no clip. Else null.
    const char* defaultClip(std::uint32_t owner, bool played) const {
        for (const auto& e : entries_) if (e.owner == owner && (e.autoPlay || played) && e.defaultClip < e.clips) return clips_[e.firstClip + e.defaultClip].name;
        return nullptr;
    }
    bool load(const std::vector<std::uint8_t>& b) {
        clear();
        if (b.empty()) return true;
        std::size_t o = 0;
        auto u32 = [&](std::uint32_t& v) { if (o + 4 > b.size()) return false; std::memcpy(&v, &b[o], 4); o += 4; return true; };
        std::uint32_t n = 0;
        if (b.size() < 8 || std::memcmp(b.data(), "HFA1", 4)) return false;
        o = 4;
        if (!u32(n) || n > 256) return false;
        for (std::uint32_t i = 0; i < n; ++i) {
            Entry e; std::uint32_t play = 0;
            if (!u32(e.owner) || !u32(e.authored) || !u32(e.defaultClip) || !u32(play) || !u32(e.clips) || e.clips > 64) return false;
            e.autoPlay = play != 0; e.firstClip = std::uint32_t(clips_.size());
            for (std::uint32_t c = 0; c < e.clips; ++c) {
                Clip clip;
                if (o + 36 > b.size()) return false;
                std::memcpy(clip.name, &b[o], 32); clip.name[31] = 0; o += 32;
                std::memcpy(&clip.fps, &b[o], 4); o += 4;
                if (!u32(clip.wrap) || !u32(clip.loopStart) || !u32(clip.count) || clip.count == 0 || clip.count > 64 ||
                    !(clip.fps > 0) || !std::isfinite(clip.fps)) return false;
                clip.first = std::uint32_t(frames_.size());
                for (std::uint32_t f = 0; f < clip.count; ++f) { std::uint32_t s = 0; if (!u32(s)) return false; frames_.push_back(s); }
                clips_.push_back(clip);
            }
            if (e.defaultClip != 0xffffffffu && e.defaultClip >= e.clips) return false;
            entries_.push_back(e);
        }
        if (o == b.size()) return true;
        if (b.size() - o < 8) return false;
        const bool particles = !std::memcmp(&b[o], "HTS3", 4);
        const bool extended = particles || !std::memcmp(&b[o], "HTS2", 4);
        if (!extended && std::memcmp(&b[o], "HTS1", 4)) return false;
        o += 4;
        if (!u32(n) || !n || n > entries_.size() || b.size() - o < (particles ? 20 : extended ? 12 : 8) * n) return false;
        for (std::uint32_t index = 0; index < n; ++index) {
            std::uint32_t owner = 0, trigger = 0, kind = 0;
            if (!u32(owner) || !u32(trigger) || !trigger || (extended && (!u32(kind) || kind > 1))) return false;
            std::uint32_t emitter = 0, emit = 0;
            if (particles && (!u32(emitter) || !u32(emit) || bool(emitter) != bool(emit) || emit > 1024)) return false;
            const auto entry = std::find_if(entries_.begin(), entries_.end(),
                                            [owner](const Entry& candidate) { return candidate.owner == owner; });
            if (entry == entries_.end() || (!kind && entry->autoPlay) || entry->defaultClip >= entry->clips || entry->touchShake)
                return false;
            entry->touchShake = true;
            touches_.push_back({std::size_t(entry - entries_.begin()), trigger, kind != 0, emitter, emit});
        }
        if (o == b.size()) return true;
        if (b.size() - o < 8 || std::memcmp(&b[o], "HTA1", 4)) return false;
        o += 4;
        if (!u32(n) || !n || n > touches_.size()) return false;
        for (std::uint32_t index = 0; index < n; ++index) {
            std::uint32_t owner = 0, choices = 0, positional = 0;
            if (!u32(owner) || !u32(choices) || !choices || choices > 32 || !u32(positional) || positional > 1 ||
                b.size() - o < 12 + 48 * choices) return false;
            auto touch = std::find_if(touches_.begin(), touches_.end(), [&](const TouchShake& candidate) {
                return entries_[candidate.entry].owner == owner;
            });
            if (touch == touches_.end() || touch->audio) return false;
            TouchAudio cue{};
            float values[3];
            std::memcpy(values, &b[o], sizeof values); o += sizeof values;
            cue.gain = values[0]; cue.low = values[1]; cue.high = values[2]; cue.positional = positional != 0;
            if (!(cue.gain >= 0 && cue.gain <= 1 && cue.low > 0 && cue.low <= cue.high && cue.high <= 3)) return false;
            cue.choices.resize(choices);
            for (auto& choice : cue.choices) {
                std::memcpy(choice.asset, &b[o], 40); o += 40;
                if (!std::memchr(choice.asset, 0, 40) || !u32(choice.path) || bool(choice.asset[0]) != bool(choice.path)) return false;
                std::memcpy(&choice.weight, &b[o], 4); o += 4;
                if (!(choice.weight > 0 && choice.weight <= 10)) return false;
            }
            touchAudio_.push_back(std::move(cue));
            touch->audio = touchAudio_.size();
        }
        return o == b.size();
    }
    bool hasTouchShakes() const { return !touches_.empty(); }
    void stepTouchShakes(float dt, RoomFsms& fsms) {
        for (auto& touch : touches_) {
            auto& entry = entries_[touch.entry];
            const unsigned contacts = fsms.touchShakeContacts(touch.trigger);
            const bool entered = (contacts & ~touch.contacts) != 0;
            touch.contacts = contacts;
            const auto& clip = clips_[entry.firstClip + entry.defaultClip];
            const float duration = float(clip.count) / clip.fps;
            if (!fsms.touchShakeActive(touch.trigger) || !fsms.touchShakeActive(entry.owner)) {
                touch.remaining = 0;
                if (!touch.tk2d) entry.clip = -1;
                continue;
            }
            const bool busy = touch.remaining > 0;
            touch.remaining = std::max(0.f, touch.remaining - dt);
            if (entered && !busy) {
                fsms.emitTouchShake(touch.emitter, touch.emit);
                if (touch.audio) playTouchAudio(touch.trigger, touchAudio_[touch.audio - 1], fsms);
                entry.clip = int(entry.defaultClip);
                entry.seconds = 0;
                touch.remaining = duration;
            } else if (entry.clip >= 0) {
                entry.seconds += dt;
                if (!touch.tk2d && !touch.remaining) entry.clip = -1;
                if (touch.tk2d && (clip.wrap == 2 || clip.wrap == 6))
                    entry.seconds = std::min(entry.seconds, duration);
                else if (touch.tk2d && clip.wrap == 0 && entry.seconds >= duration)
                    entry.seconds = std::fmod(entry.seconds, duration);
                else if (touch.tk2d && clip.wrap == 1 && entry.seconds >= duration) {
                    const auto loopStart = clip.loopStart < clip.count ? clip.loopStart : 0u;
                    const float loopDuration = float(clip.count - loopStart) / clip.fps;
                    entry.seconds = duration + std::fmod(entry.seconds - duration, loopDuration);
                } else if (touch.tk2d && clip.wrap == 3 && clip.count > 1) {
                    const float period = 2.f * float(clip.count - 1) / clip.fps;
                    if (entry.seconds >= period) entry.seconds = std::fmod(entry.seconds, period);
                } else if (touch.tk2d && clip.count == 1) entry.seconds = 0;
            }
        }
    }
    // The room bank is replaced on every scene load: draws are found again before the next present.
    void attach(RoomVisualBank* room) { room_ = room; bound_ = false; }
    const RoomVisualBank* room() const { return room_; }
    // Find the draws before a renderer sorts them into fixed and moving ones: animates() knows the art that follows a
    // physics body only after this. A renderer that asked earlier cached walking enemies as fixed art.
    void prepare(const RoomFsms& fsms) { if (room_ && !bound_) bind(fsms); }
    // Objects whose baked draw this bank re-poses (clip frames, facing, position): renderers must not cache them.
    bool animates(std::uint32_t owner) const { for (const auto& e : entries_) if (e.owner == owner) return true; return false; }
    // Test dump: owner, bound to its art (draw found), clip playing, sprite swaps so far.
    template <class F> void visit(F f) const {
        for (const auto& e : entries_)
            f(e.owner, e.draw >= 0, e.clip >= 0 ? clips_[e.firstClip + std::uint32_t(e.clip)].name : "", e.frameChanges);
    }
    // Seconds of a clip on an object, for Tk2dPlayAnimationWithEvents / WatchAnimationEvents (-1: unknown).
    float clipFrameSeconds(std::uint32_t owner, const char* name, std::uint32_t frame) const {
        for (const auto& e : entries_) if (e.owner == owner) {
            const int c = find(e, name);
            if (c < 0) return -1;
            const Clip& k = clips_[e.firstClip + std::uint32_t(c)];
            return float(std::min(frame, k.count - 1)) / k.fps;
        }
        return -1;
    }
    float clipSeconds(std::uint32_t owner, const char* name) const {
        for (const auto& e : entries_) if (e.owner == owner) {
            const int c = find(e, name);
            if (c < 0) return -1;
            const Clip& k = clips_[e.firstClip + std::uint32_t(c)];
            return k.wrap == 6 ? 0.f : float(k.count) / k.fps;
        }
        return -1;
    }
    float completionSeconds(std::uint32_t owner, const char* name, std::uint32_t frame) const {
        for (const auto& entry : entries_) if (entry.owner == owner) {
            const int index = *name ? find(entry, name) :
                (entry.defaultClip != 0xffffffffu ? int(entry.defaultClip) : -1);
            if (index < 0) return -1;
            const Clip& clip = clips_[entry.firstClip + std::uint32_t(index)];
            if (clip.wrap == 6) return 0;
            if (clip.wrap != 2) return -1;
            return float(clip.count - std::min(frame, clip.count - 1)) / clip.fps;
        }
        return -1;
    }
    // Seconds and calls that reached present() (test dump: is the clip clock running?).
    float presentedSeconds = 0; std::uint32_t presentCalls = 0;
    void present(float dt, const RoomFsms& fsms) {
        ++presentCalls;
        if (!room_ || !(dt >= 0) || !std::isfinite(dt)) return;
        presentedSeconds += dt;
        if (!bound_) bind(fsms);
        if (entries_.empty()) return;
        for (auto& e : entries_) {
            if (e.draw < 0) continue;
            const auto* o = fsms.object(e.owner);
            if (!e.touchShake && o && o->clipPlays != e.plays) {
                e.plays = o->clipPlays; e.seconds = 0;
                e.clip = find(e, o->clip.c_str());
                // PlayFromFrame (Tk2dPlayFrame) with no clip played yet replays the default clip.
                if (e.clip < 0 && o->clip.empty() && e.defaultClip != 0xffffffffu) e.clip = int(e.defaultClip);
                // It starts on its frame: tk2d sets clipTime = frame, so the clock starts frame / fps in.
                if (e.clip >= 0 && o->clipFrame) {
                    const Clip& c = clips_[e.firstClip + std::uint32_t(e.clip)];
                    e.seconds = float(std::min(o->clipFrame, c.count - 1)) / c.fps;
                }
            } else if (e.clip < 0 && (!o || o->clipPlays == 0) && e.autoPlay && e.defaultClip != 0xffffffffu) {
                e.clip = int(e.defaultClip); e.seconds = 0;
            }
            std::uint32_t sprite = e.authored;
            if (e.clip >= 0) {
                const Clip& c = clips_[e.firstClip + std::uint32_t(e.clip)];
                if (!e.touchShake && !(o && o->clipPaused)) e.seconds += dt;
                sprite = frames_[c.first + frame(c, e.seconds)];
            }
            auto& draw = room_->draws[std::size_t(e.draw)];
            bool moved = false;
            if (o) {
                // Transform scale (SetScale / FlipScale / iTweenScaleBy) times the tk2d sprite scale (Tk2dSpriteSetScale).
                const float tsx = std::isfinite(o->scaleX) && o->scaleX != 0 ? o->scaleX : 1.f;
                const float tsy = std::isfinite(o->scaleY) && o->scaleY != 0 ? o->scaleY : 1.f;
                const float s = (tsx * e.invScaleX) * o->spriteScaleX;
                const float sy = (tsy * e.invScaleY) * o->spriteScaleY;
                const float dx = o->x - e.x0, dy = o->y - e.y0;
                const float z = e.baseZ + o->drawDepthOffset;
                if (draw.values[6] != z) { draw.values[6] = z; moved = true; }
                const float dr = std::isfinite(o->angle) ? o->angle - e.r0 : 0.f;
                if (s != e.applied || sy != e.appliedY || dx != e.ax || dy != e.ay || dr != e.ar) {
                    auto& v = draw.values; const auto& b = e.base;
                    // Scale about the baked pivot, then turn by the change of the object's angle about it, then move.
                    const float l0 = b[0] * s, l1 = b[1] * s, l3 = b[3] * sy, l4 = b[4] * sy;
                    const float px = s * (b[2] - e.x0), py = sy * (b[5] - e.y0);
                    const float c = std::cos(dr * .0174532925f), n = std::sin(dr * .0174532925f);
                    v[0] = c * l0 - n * l3; v[1] = c * l1 - n * l4; v[2] = e.x0 + c * px - n * py + dx;
                    v[3] = n * l0 + c * l3; v[4] = n * l1 + c * l4; v[5] = e.y0 + n * px + c * py + dy;
                    e.applied = s; e.appliedY = sy; e.ax = dx; e.ay = dy; e.ar = dr; moved = true;
                }
            }
            if ((draw.sprite != sprite || moved) && sprite < room_->atlas.sprites.size()) {
                e.frameChanges += draw.sprite != sprite;
                draw.sprite = sprite;
                if (room_->cameraBounds.size() == room_->draws.size())
                    room_->cameraBounds[std::size_t(e.draw)] = roomCameraBounds(room_->atlas.sprites[sprite], draw);
            }
        }
    }
private:
    int find(const Entry& e, const char* name) const {
        if (!name || !*name) return -1;
        for (std::uint32_t c = 0; c < e.clips; ++c) if (!std::strcmp(clips_[e.firstClip + c].name, name)) return int(c);
        return -1;
    }
    // tk2dSpriteAnimationClip.WrapMode: 0 Loop, 1 LoopSection, 2 Once, 3 PingPong, 6 Single.
    static std::uint32_t frame(const Clip& c, float seconds) {
        const auto i = std::uint32_t(seconds * c.fps);
        switch (c.wrap) {
        case 0: return i % c.count;
        case 1: { const auto s = c.loopStart < c.count ? c.loopStart : 0u; return i < s ? i : s + (i - s) % (c.count - s); }
        case 3: { if (c.count < 2) return 0; const auto p = 2 * (c.count - 1), k = i % p; return k < c.count ? k : p - k; }
        case 6: return 0;
        default: return i < c.count ? i : c.count - 1;
        }
    }
    void bind(const RoomFsms& fsms) {
        // A sprite on a physics body (FK Floor Bit 1..3: SpriteRenderer, Rigidbody2D) has no clips, so the HFA1
        // table has no entry for it and its baked art stayed where it was exported while the body fell. Such objects
        // get an entry that only re-poses the art (Unity draws the renderer at the transform).
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [](const Entry& e) { return e.follow; }), entries_.end());
        for (const auto& o : fsms.loadedObjects()) {
            if (!o.renderer || (o.flags & 128) || !fsms.hasFall(o.owner) || animates(o.owner)) continue;
            // One entry per baked draw: a large sprite can be baked as several draws, all of them move with the body.
            for (std::size_t i = 0; i < room_->draws.size(); ++i) if (room_->draws[i].owner == o.owner) {
                Entry e; e.owner = o.owner; e.authored = room_->draws[i].sprite; e.follow = true; e.draw = int(i);
                e.firstClip = std::uint32_t(clips_.size());
                entries_.push_back(e);
            }
        }
        for (auto& e : entries_) {
            if (!e.follow) {
                e.draw = -1; int count = 0;
                for (std::size_t i = 0; i < room_->draws.size(); ++i) if (room_->draws[i].owner == e.owner) { e.draw = int(i); ++count; }
                // Art that does not match the table keeps its authored pose rather than showing wrong frames.
                if (count != 1 || room_->draws[std::size_t(e.draw)].sprite != e.authored) { e.draw = -1; continue; }
            }
            const auto& v = room_->draws[std::size_t(e.draw)].values;
            for (int k = 0; k < 6; ++k) e.base[std::size_t(k)] = v[std::size_t(k)];
            e.baseZ = v[6];
            const auto* o = fsms.object(e.owner);
            const auto* authored = fsms.loadedObject(e.owner);
            e.invScaleX = authored && authored->scaleX != 0 ? 1.f / authored->scaleX : 1.f;
            e.invScaleY = authored && authored->scaleY != 0 ? 1.f / authored->scaleY : 1.f;
            e.x0 = o ? o->initialX : v[2]; e.y0 = o ? o->initialY : v[5];
            e.applied = e.appliedY = 1; e.ax = e.ay = 0;
            e.r0 = o && std::isfinite(o->angle) ? o->angle : 0.f; e.ar = 0;
        }
        bound_ = true;
    }
    void playTouchAudio(std::uint32_t trigger, const TouchAudio& cue, RoomFsms& fsms) {
        auto random = [&] {
            touchAudioSeed_ = touchAudioSeed_ * 1664525u + 1013904223u;
            return float(touchAudioSeed_ >> 8) / 16777216.f;
        };
        const auto* selected = &cue.choices.back();
        if (cue.choices.size() > 1) {
            float total = 0;
            for (const auto& choice : cue.choices) total += choice.weight;
            float threshold = random() * total;
            for (const auto& choice : cue.choices) {
                if (threshold < choice.weight) { selected = &choice; break; }
                threshold -= choice.weight;
            }
        }
        if (!selected->path) return;
        const auto* object = fsms.object(trigger);
        if (!object) return;
        const float pitch = cue.low == cue.high ? cue.high : cue.low + (cue.high - cue.low) * random();
        fsmAudio().play({selected->asset, selected->path}, trigger, cue.gain, pitch, false, true,
                        object->x, object->y, cue.positional);
    }
    std::vector<Entry> entries_;
    std::vector<Clip> clips_;
    std::vector<std::uint32_t> frames_;
    std::vector<TouchShake> touches_;
    std::vector<TouchAudio> touchAudio_;
    std::uint32_t touchAudioSeed_ = 1;
    RoomVisualBank* room_ = nullptr;
    bool bound_ = false;
};
}  // namespace hk3ds
