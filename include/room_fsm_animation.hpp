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
        bool autoPlay = false;
        int draw = -1, clip = -1;    // bound draw index; clip playing (-1: authored pose)
        std::uint32_t plays = 0;     // RoomFsms::Object::clipPlays seen
        float seconds = 0;
        std::uint32_t frameChanges = 0;  // sprite swaps on the bound draw (what the player sees animate)
        // Authored draw transform and the object's position/scale it was baked at: SetScale/FlipScale (facing)
        // and SetPosition move the baked draw like Unity moves the live object.
        std::array<float, 6> base{}; float x0 = 0, y0 = 0, applied = 1, appliedY = 1, ax = 0, ay = 0;
        // Rotation the object had when baked (r0) and last applied (ar): physics debris turns (Colosseum rocks).
        float r0 = 0, ar = 0;
    };
    void clear() { entries_.clear(); clips_.clear(); frames_.clear(); bound_ = false; }
    bool empty() const { return entries_.empty(); }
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
        return o == b.size();
    }
    // The room bank is replaced on every scene load: draws are found again before the next present.
    void attach(RoomVisualBank* room) { room_ = room; bound_ = false; }
    const RoomVisualBank* room() const { return room_; }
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
    // Seconds and calls that reached present() (test dump: is the clip clock running?).
    float presentedSeconds = 0; std::uint32_t presentCalls = 0;
    void present(float dt, const RoomFsms& fsms) {
        ++presentCalls;
        if (!room_ || entries_.empty() || !(dt >= 0) || !std::isfinite(dt)) return;
        presentedSeconds += dt;
        if (!bound_) bind(fsms);
        for (auto& e : entries_) {
            if (e.draw < 0) continue;
            const auto* o = fsms.object(e.owner);
            if (o && o->clipPlays != e.plays) {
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
                if (!(o && o->clipPaused)) e.seconds += dt;
                sprite = frames_[c.first + frame(c, e.seconds)];
            }
            auto& draw = room_->draws[std::size_t(e.draw)];
            bool moved = false;
            if (o) {
                // Transform scale (SetScale / FlipScale / iTweenScaleBy) times the tk2d sprite scale (Tk2dSpriteSetScale).
                const float tsx = std::isfinite(o->scaleX) && o->scaleX != 0 ? o->scaleX : 1.f;
                const float tsy = std::isfinite(o->scaleY) && o->scaleY != 0 ? o->scaleY : 1.f;
                const float s = tsx * o->spriteScaleX, sy = tsy * o->spriteScaleY;
                const float dx = o->x - e.x0, dy = o->y - e.y0;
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
        for (auto& e : entries_) {
            e.draw = -1; int count = 0;
            for (std::size_t i = 0; i < room_->draws.size(); ++i) if (room_->draws[i].owner == e.owner) { e.draw = int(i); ++count; }
            // Art that does not match the table keeps its authored pose rather than showing wrong frames.
            if (count != 1 || room_->draws[std::size_t(e.draw)].sprite != e.authored) { e.draw = -1; continue; }
            const auto& v = room_->draws[std::size_t(e.draw)].values;
            for (int k = 0; k < 6; ++k) e.base[std::size_t(k)] = v[std::size_t(k)];
            const auto* o = fsms.object(e.owner);
            e.x0 = o ? o->initialX : v[2]; e.y0 = o ? o->initialY : v[5]; e.applied = 1; e.ax = e.ay = 0;
            e.r0 = o && std::isfinite(o->angle) ? o->angle : 0.f; e.ar = 0;
        }
        bound_ = true;
    }
    std::vector<Entry> entries_;
    std::vector<Clip> clips_;
    std::vector<std::uint32_t> frames_;
    RoomVisualBank* room_ = nullptr;
    bool bound_ = false;
};
}  // namespace hk3ds
