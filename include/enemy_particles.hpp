#pragma once
// Particle emitters on room-table objects that the enemy FSMs toggle (HRE1 section of room-objects.bin,
// tools/psp/export_enemy_particles.py): PlayParticleEmitter / StopParticleEmitter / SetParticleEmission /
// SetParticleEmissionRate act on them. One compact pool per room, sized from the section's live-particle total, so a
// room without such emitters spends nothing. Simulation follows Unity's ParticleSystem modules the exporter keeps:
// start lifetime / speed / size / rotation / colour, gravity, velocity / force over lifetime, clamp velocity, rotation
// over lifetime and by speed, colour and size over lifetime (16 samples).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace hk3ds {
class EnemyParticles {
public:
    static constexpr unsigned samples = 16, floats = 52;
    enum Flag : unsigned { Looping = 1, PlayOnAwake = 2, World = 4, EmissionOn = 8, ColorLife = 16, SizeLife = 32,
                           Force = 64, Clamp = 128, RotLife = 256, RotSpeed = 512, VelLife = 1024,
                           // SpawnBlood emitters only (tools/psp/export_enemy_particles.py blood_records):
                           Arc = 2048, Sheet = 4096, Stretch = 8192, Kill = 16384, Sub = 32768 };
    struct Emitter {
        std::uint32_t owner = 0, need = 0; unsigned texture = 0, flags = 0, shape = 0, bursts = 0;
        float duration = 0;
        std::array<float, floats> f{};
        std::array<std::array<float, 4>, samples> color{};
        std::array<float, samples> size{};
        // Run state: playing (isPlaying), emitting (emission.enabled), time into the duration, emission remainder.
        bool playing = false, emitting = true, prewarm = false, starting = false;
        bool listed = false;  // in running_
        std::uint8_t trigger = 0;
        bool hitThisFrame = false;
        float hitRotation = 0;
        unsigned liveCount = 0;
        float time = 0, carry = 0, rate = 0;
        float x = 0, y = 0;  // the owner's world position this frame (set by the game)
        std::array<float, 6> cone{1, 0, 0, 1, 0, 0};
    };
    struct Particle { float x, y, vx, vy, age, life, size, angle, spin; std::uint16_t emitter, alive; std::uint8_t r, g, b, a, row; };
    // One call's emission (SpawnBlood, a collision sub-emitter): origin, start speed range, arc in degrees from angle,
    // and an optional start colour that replaces the emitter's.
    struct Shot { float x, y, lo, hi, angle, arc; bool tint; std::uint8_t r, g, b, a; };
    static constexpr std::uint32_t kBlood = 0x7ff00010u;
    static constexpr std::uint32_t poolSlots = 3072;  // live particles of a room, all emitters together

    // HRE1 body (after the tag): u32 count, then records. Returns bytes used, 0 on a malformed section.
    std::size_t load(const std::uint8_t* p, std::size_t n) {
        clear();
        if (n < 4) return 0;
        std::uint32_t count; std::memcpy(&count, p, 4);
        constexpr std::size_t head = 20, rec = head + 4 * (floats + samples * 5);
        if (n < 4 + rec * std::size_t(count)) return 0;
        emitters_.resize(count);
        std::uint32_t total = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::uint8_t* r = p + 4 + rec * i; auto& e = emitters_[i];
            std::uint16_t tex, flags; std::memcpy(&e.owner, r, 4); std::memcpy(&tex, r + 4, 2); std::memcpy(&flags, r + 6, 2);
            e.texture = tex; e.flags = flags; e.shape = r[8]; e.bursts = r[9];
            e.prewarm = (flags & Looping) && r[10];
            e.trigger = r[11] <= 4 ? r[11] : 0;
            std::memcpy(&e.duration, r + 12, 4); std::memcpy(&e.need, r + 16, 4);
            std::memcpy(e.f.data(), r + head, 4 * floats);
            std::memcpy(e.color.data(), r + head + 4 * floats, 4 * 4 * samples);
            std::memcpy(e.size.data(), r + head + 4 * floats + 16 * samples, 4 * samples);
            if (!std::isfinite(e.duration) || e.need > 20000) { clear(); return 0; }
            total += e.need;
        }
        // Every pooled copy of an effect has its own emitter, so the sum counts effects that never play together:
        // 19,061 slots (900 KB) in Crossroads_10, where a False Knight fight has 1,014 particles at most. On a PSP-1000
        // that memory is texture pages; without it the arena reloaded ten pages a frame.
        total = std::min<std::uint32_t>(total, poolSlots);
        particles_.assign(total, Particle{});
        used_.assign((total + 31) / 32, 0);
        reset();
        return 4 + rec * std::size_t(count);
    }
    void clear() { emitters_.clear(); particles_.clear(); used_.clear(); running_.clear(); pending_.clear(); subs_.clear(); free_ = 0; live_ = 0; seed_ = 1; }
    bool empty() const { return emitters_.empty(); }
    // Room entry: playOnAwake emitters start, the rest wait for PlayParticleEmitter.
    void reset() {
        for (auto& p : particles_) p.alive = 0;
        std::fill(used_.begin(), used_.end(), 0u);
        free_ = 0; live_ = 0; subs_.clear();
        for (auto& e : emitters_) {
            e.playing = !e.trigger && (e.flags & PlayOnAwake) != 0; e.emitting = (e.flags & EmissionOn) != 0;
            e.hitThisFrame = false;
            e.liveCount = 0;
            e.starting = e.prewarm; e.time = e.carry = 0; e.rate = e.f[1];
            e.listed = false;
        }
        running_.clear();
        for (auto& e : emitters_) if (e.playing) mark(e);
    }
    Emitter* find(std::uint32_t owner) { for (auto& e : emitters_) if (!e.trigger && e.owner == owner) return &e; return nullptr; }
    bool suppressKillFreeze(std::uint32_t owner) const {
        for (const auto& emitter : emitters_) if (emitter.owner == owner && emitter.trigger == 2) return true;
        return false;
    }
    bool playDeath(std::uint32_t owner, float x, float y, bool* started = nullptr) {
        if (started) *started = false;
        for (auto& e : emitters_) {
            if (!e.trigger || e.trigger >= 3 || e.owner != owner || e.playing) continue;
            e.x = x; e.y = y; e.time = e.carry = 0;
            e.playing = true; mark(e);
            if (started) *started = true;
            return e.trigger == 1;
        }
        return false;
    }
    void playHit(std::uint32_t owner, float x, float y, float direction) {
        if (!std::isfinite(direction)) return;
        for (auto& emitter : emitters_) {
            if (emitter.trigger < 3 || emitter.owner != owner || emitter.hitThisFrame) continue;
            constexpr float rotations[][4] = {{-45, 45, -225, 225}, {-22.5f, 70, 160, -110}};
            const float wrapped = std::fmod(direction, 360.f);
            const unsigned cardinal = unsigned((wrapped + 405.f) / 90.f) % 4;
            emitter.hitRotation = rotations[emitter.trigger - 3][cardinal];
            emitter.x = x; emitter.y = y; emitter.time = emitter.carry = 0;
            emitter.playing = emitter.hitThisFrame = true; mark(emitter);
        }
    }
    // ParticleSystem.Play (PlayParticleEmitter with emit 0) restarts the duration; Emit(n) spawns n at once.
    void play(std::uint32_t owner, int emit = 0) {
        Emitter* e = find(owner); if (!e) return;
        if (emit > 0) { for (int i = 0; i < emit; ++i) spawn(*e); return; }
        if (!e->playing) { e->playing = true; mark(*e); e->starting = e->prewarm; e->time = 0; e->carry = 0; }
    }
    // ParticleSystem.Stop: no new particles; live ones finish their lifetime.
    void stop(std::uint32_t owner) { if (Emitter* e = find(owner)) e->playing = false; }
    void emission(std::uint32_t owner, bool on) { if (Emitter* e = find(owner)) e->emitting = on; }
    void emissionRate(std::uint32_t owner, float rate) { if (Emitter* e = find(owner)) e->rate = rate; }
    // ParticleSystem.startSpeed = v: a constant start speed (both ends of the range).
    void emissionSpeed(std::uint32_t owner, float v) { if (Emitter* e = find(owner)) e->f[4] = e->f[5] = v; }
    void place(std::uint32_t owner, float x, float y) { if (Emitter* e = find(owner)) { e->x = x; e->y = y; } }
    // GlobalPrefabDefaults.SpawnBlood: the blood emitter bursts lo..hi particles now at (x, y), speed lo..hi, over the arc
    // from angle (degrees); rgba (0..1) replaces the start colour. Nothing in a room without the blood records.
    void blood(float x, float y, int lo, int hi, float speedLo, float speedHi, float angle, float arc, const float* rgba) {
        Emitter* e = find(kBlood); if (!e || hi <= 0) return;
        Shot s{x, y, speedLo, speedHi, angle, arc, rgba != nullptr, 0, 0, 0, 0};
        if (rgba) { auto b = [](float v) { return std::uint8_t(std::fmin(255.f, std::fmax(0.f, v * 255.f))); }; s.r = b(rgba[0]); s.g = b(rgba[1]); s.b = b(rgba[2]); s.a = b(rgba[3]); }
        int n = lo + int(unit() * float(hi - lo + 1)); if (n > hi) n = hi;
        for (int i = 0; i < n; ++i) spawn(*e, &s);
    }
    // Terrain ray (Kill emitters): true and the distance when (x, y) + (dx, dy) * length hits terrain. Set by the room.
    bool (*terrain)(void*, float, float, float, float, float, float&) = nullptr;
    void* terrainCtx = nullptr;

    void update(float dt) {
        if (dt <= 0) return;
        // Emitters that neither play nor own a live particle leave the list here. A step reads only the others: a room
        // has up to 916 emitters of 600 bytes, and a pooled wave looked through all of them each frame.
        std::size_t kept = 0;
        for (std::size_t i = 0; i < running_.size(); ++i) {
            auto& e = emitters_[running_[i]];
            e.hitThisFrame = false;
            if (!e.playing && !e.liveCount) { e.listed = false; continue; }
            running_[kept++] = running_[i];
        }
        running_.resize(kept);
        for (std::size_t i = 0, next = 0; ; next = std::size_t(running_[i]) + 1) {
            while (i < running_.size() && running_[i] < next) ++i;  // a spawn may add an emitter to the list
            if (i == running_.size()) break;
            auto& e = emitters_[running_[i]];
            if (!e.playing) continue;
            if (e.starting) prewarm(e);
            emitStep(e, dt);
        }
        advance(dt, 1);
    }
    // Emitters that play or own live particles (a few that just ended may still be among them), in emitter order.
    const std::vector<std::uint16_t>& running() const { return running_; }
private:
    std::vector<std::uint16_t> running_;
    void mark(Emitter& e) {
        if (e.listed) return;
        e.listed = true;
        const auto index = std::uint16_t(&e - emitters_.data());
        running_.insert(std::upper_bound(running_.begin(), running_.end(), index), index);
    }
    void prewarm(Emitter& e) {
        e.starting = false;
        if (!e.emitting || !(e.duration > 0) || (!e.bursts && !(e.rate > 0))) return;
        constexpr float tick = 1.f / 30;
        const float frames = std::fmin(e.duration * 30, 1800.f);
        for (unsigned i = 0; i < frames; ++i) {
            const float dt = tick * std::fmin(1.f, frames - i);
            emitStep(e, dt, 2);
            advance(dt, 2);
        }
        e.time = 0;
        stepLive([](Particle& p) { if (p.alive == 2) p.alive = 1; });
    }
    void emitStep(Emitter& e, float dt, unsigned cohort = 1) {
        if (e.trigger) dt = std::min(dt, std::max(0.f, e.duration - e.time));
        if (e.emitting) {
            if (e.trigger) {
                const int before = int(e.rate * e.time);
                const int after = int(e.rate * std::min(e.duration, e.time + dt));
                for (int birth = before; birth < after; ++birth) spawn(e, nullptr, cohort);
            } else {
                e.carry += e.rate * dt;
                while (e.carry >= 1) { e.carry -= 1; spawn(e, nullptr, cohort); }
            }
            // Bursts: (time, count) pairs at f[42..45].
            for (unsigned b = 0; b < e.bursts && b < 2; ++b) {
                const float at = e.f[42 + 2 * b];
                if (e.time <= at && e.time + dt > at) for (int i = 0; i < int(e.f[43 + 2 * b]); ++i) spawn(e, nullptr, cohort);
            }
        }
        e.time += dt;
        if (e.duration > 0 && e.time >= e.duration) { if (e.flags & Looping) e.time -= e.duration; else e.playing = false; }
    }
    void advance(float dt, unsigned cohort) {
        // Collision sub-emitter instances (the splash): each plays its own duration at its rateOverTime from the hit
        // point, after the burst it fired on birth. Only Kill / Sub emitters create them (the SpawnBlood records).
        for (std::size_t i = 0; cohort == 1 && i < subs_.size();) {
            auto& s = subs_[i]; Emitter& se = emitters_[s.emitter];
            s.carry += se.f[1] * dt;
            while (s.carry >= 1) { s.carry -= 1; spawn(se, &s.shot); }
            s.time += dt;
            if (s.time >= se.duration) { s = subs_.back(); subs_.pop_back(); } else ++i;
        }
        constexpr float gravity = -9.81f;
        // Only live particles are stepped, in slot order.
        stepLive([&](Particle& p) {
            if (p.alive != cohort) return;
            p.age += dt;
            Emitter& e = emitters_[p.emitter];
            if (p.age >= p.life) { drop(p, e); return; }
            const float* f = e.f.data();
            p.vy += gravity * mid(f[10], f[11]) * dt;
            float ax = 0, ay = 0, vx = 0, vy = 0;
            if (e.flags & Force) { ax = mid(f[30], f[31]); ay = mid(f[32], f[33]); }
            if (e.flags & VelLife) { vx = mid(f[26], f[27]); vy = mid(f[28], f[29]); }
            p.vx += ax * dt; p.vy += ay * dt;
            if (e.flags & Clamp) {
                const float lim = f[34], s = std::sqrt(p.vx * p.vx + p.vy * p.vy);
                if (s > lim && s > 0) { const float k = 1 - f[35] * (1 - lim / s); p.vx *= k; p.vy *= k; }
            }
            const float mx = (p.vx + vx) * dt, my = (p.vy + vy) * dt;
            // Collision (blood): a particle reaching the terrain dies there and fires its collision sub-emitter (splash),
            // which inherits its colour.
            if ((e.flags & Kill) && terrain && (mx != 0 || my != 0)) {
                const float len = std::sqrt(mx * mx + my * my); float hit = 0;
                if (terrain(terrainCtx, p.x, p.y, mx / len, my / len, len, hit) && hit <= len) {
                    drop(p, e);
                    const unsigned sub = unsigned(e.f[50]);
                    if ((e.flags & Sub) && sub < emitters_.size()) {
                        const Emitter& se = emitters_[sub];
                        pending_.push_back({sub, Shot{p.x + mx / len * hit, p.y + my / len * hit, se.f[4], se.f[5], 0, 0, true, p.r, p.g, p.b, p.a}});
                    }
                    return;
                }
            }
            p.x += mx; p.y += my;
            float spin = p.spin;
            if (e.flags & RotSpeed) {
                const float s = std::sqrt(p.vx * p.vx + p.vy * p.vy), lo = f[40], hi = f[41];
                const float t = hi > lo ? std::fmin(1.f, std::fmax(0.f, (s - lo) / (hi - lo))) : 0.f;
                spin += f[38] + (f[39] - f[38]) * t;
            }
            p.angle += spin * dt;
        });
        // Collision sub-emitters (splash, its first burst), spawned after the walk so this step is not disturbed.
        for (const auto& q : pending_) {
            Emitter& se = emitters_[q.emitter]; const int n = int(se.f[43]); for (int i = 0; i < n; ++i) spawn(se, &q.shot);
            if (se.f[1] > 0 && se.duration > 0 && subs_.size() < 64) subs_.push_back({q.emitter, q.shot, 0.f, 0.f});
        }
        pending_.clear();
    }
public:
    // Colour and size of a live particle now (over-lifetime curves times the start values).
    void look(const Particle& p, float& size, std::array<float, 4>& rgba) const {
        const Emitter& e = emitters_[p.emitter];
        const float t = p.life > 0 ? p.age / p.life : 0;
        const float k = t * float(samples - 1); const unsigned i = unsigned(k) < samples - 1 ? unsigned(k) : samples - 2; const float u = k - float(i);
        size = p.size * ((e.flags & SizeLife) ? e.size[i] + (e.size[i + 1] - e.size[i]) * u : 1.f);
        const float base[4] = {p.r / 255.f, p.g / 255.f, p.b / 255.f, p.a / 255.f};
        for (int c = 0; c < 4; ++c)
            rgba[c] = base[c] * ((e.flags & ColorLife) ? e.color[i][c] + (e.color[i + 1][c] - e.color[i][c]) * u : 1.f);
    }
    // Particle textures the records index (0..n-1): the last n sprites of the room atlas (tools/psp/transcode_room.py).
    unsigned textureCount() const { unsigned n = 0; for (const auto& e : emitters_) n = e.texture + 1 > n ? e.texture + 1 : n; return n; }
    // Live particles in slot order. New ones take slots round the whole pool (up to 19,000 in a room), so walking the
    // pool itself read all of it for a few live ones, three times a frame.
    template <class F> void eachLive(F&& f) const { walk(*this, f); }
    const std::vector<Emitter>& emitters() const { return emitters_; }
    // ParticleSystem.IsAlive of one emitter: still emitting, or some of its particles live.
    bool alive(std::size_t i) const {
        if (i >= emitters_.size()) return false;
        if (emitters_[i].playing) return true;
        return emitters_[i].liveCount != 0;
    }
    std::vector<Emitter>& emitters() { return emitters_; }
    std::size_t live() const { return live_; }

private:
    std::vector<Emitter> emitters_;
    std::vector<Particle> particles_;
    struct Pending { unsigned emitter; Shot shot; };
    std::vector<Pending> pending_;
    struct SubInstance { unsigned emitter; Shot shot; float time, carry; };
    std::vector<SubInstance> subs_;  // live collision sub-emitter instances (rate over their duration)
    std::vector<std::uint32_t> used_;  // one bit per slot of particles_: alive
    template <class F> void stepLive(F&& f) { walk(*this, f); }
    template <class Self, class F> static void walk(Self& self, F& f) {
        if (!self.live_) return;
        for (std::size_t w = 0; w < self.used_.size(); ++w)
            for (std::uint32_t bits = self.used_[w]; bits; bits &= bits - 1)
                f(self.particles_[w * 32 + unsigned(__builtin_ctz(bits))]);
    }
    void drop(Particle& p, Emitter& e) {
        const std::size_t slot = std::size_t(&p - particles_.data());
        p.alive = 0; used_[slot / 32] &= ~(1u << (slot % 32)); --live_; --e.liveCount;
    }
    std::size_t free_ = 0, live_ = 0;
    std::uint32_t seed_ = 1;
    float unit() { seed_ = seed_ * 1664525u + 1013904223u; return float(seed_ >> 8) / 16777216.f; }
    float pick(float lo, float hi) { return lo + (hi - lo) * unit(); }
    static float mid(float lo, float hi) { return (lo + hi) * .5f; }
    void spawn(Emitter& e, const Shot* shot = nullptr, unsigned cohort = 1) {
        // maxParticles belongs to the emitter: with only the shared pool as a limit, a swarm of 7 glow bugs filled the room's
        // whole pool (Crossroads_19: 1882 live, 32 screens of fill a frame).
        if (e.liveCount >= e.need) return;
        // First free slot from a rolling cursor; a full pool skips the particle.
        const std::size_t n = particles_.size();
        for (std::size_t k = 0; k < n; ++k) {
            Particle& p = particles_[(free_ + k) % n];
            if (p.alive) continue;
            free_ = (free_ + k + 1) % n;
            const float* f = e.f.data();
            // Shape: circle / sphere radius f[20], box half extents f[22], f[23]. f[24], f[25] hold the emitter's
            // transform localPosition, which its world position (e.x, e.y: the owner's table position, a child's
            // includes its local offset) already has: adding it again moved child emitters by their offset twice
            // (Crossroads_10 Dust 2 under Slope fell 2.8 units low).
            float ox = 0, oy = 0, dir = 0, dx = 0, dy = 0;
            const bool cone = !shot && e.shape == 4 && e.trigger < 3;
            if (shot && (e.flags & Arc)) {
                // Circle shape with an arc (SpawnBlood): from the centre outwards, at an angle in [angle, angle + arc].
                dir = (shot->angle + pick(0.f, shot->arc)) * .017453293f;
                const float r = f[20] * std::sqrt(unit()); ox = r * std::cos(dir); oy = r * std::sin(dir);
            } else if (e.trigger >= 3) {
                dir = (e.hitRotation + pick(0.f, f[21])) * .017453293f;
                const float radius = f[20] * std::sqrt(unit());
                ox = radius * std::cos(dir); oy = radius * std::sin(dir);
            } else if (cone) {
                const float azimuth = pick(0.f, 6.2831853f), radius = std::sqrt(unit());
                const float u = std::cos(azimuth), v = std::sin(azimuth);
                const float spread = std::atan(radius * std::tan(f[21] * .017453293f));
                const float planarX = e.cone[0] * u + e.cone[2] * v;
                const float planarY = e.cone[1] * u + e.cone[3] * v;
                ox = f[20] * radius * planarX; oy = f[20] * radius * planarY;
                dx = planarX * std::sin(spread) + e.cone[4] * std::cos(spread);
                dy = planarY * std::sin(spread) + e.cone[5] * std::cos(spread);
            } else {
                if (e.shape == 5) { ox = pick(-f[22], f[22]); oy = pick(-f[23], f[23]); }
                else { const float a = pick(0.f, 6.2831853f), r = f[20] * std::sqrt(unit()); ox = r * std::cos(a); oy = r * std::sin(a); dir = a; }
                if (!e.trigger) dir = pick(0.f, 6.2831853f);
            }
            const float speed = shot ? pick(shot->lo, shot->hi) : pick(f[4], f[5]);
            p.x = (shot ? shot->x : e.x) + ox; p.y = (shot ? shot->y : e.y) + oy;
            p.vx = speed * (cone ? dx : std::cos(dir)); p.vy = speed * (cone ? dy : std::sin(dir));
            p.age = 0; p.life = pick(f[2], f[3]); p.size = pick(f[6], f[7]); p.angle = pick(f[8], f[9]);
            p.spin = (e.flags & RotLife) ? pick(f[36], f[37]) : 0.f;
            const float t = unit();
            auto ch = [&](int c) { return std::uint8_t(std::fmin(255.f, std::fmax(0.f, (f[12 + c] + (f[16 + c] - f[12 + c]) * t) * 255.f))); };
            p.r = ch(0); p.g = ch(1); p.b = ch(2); p.a = ch(3);
            if (shot && shot->tint) { p.r = shot->r; p.g = shot->g; p.b = shot->b; p.a = shot->a; }
            p.row = 0;
            if (e.flags & Sheet) { const float rows = f[48] > 1 ? f[48] : 1.f; p.row = std::uint8_t(std::fmin(rows - 1, std::floor(unit() * rows))); }
            if (f[51] > 0) p.size *= f[51];
            p.emitter = std::uint16_t(&e - emitters_.data()); p.alive = cohort; ++live_; ++e.liveCount; mark(e);
            { const std::size_t slot = std::size_t(&p - particles_.data()); used_[slot / 32] |= 1u << (slot % 32); }
            return;
        }
    }
};
}
