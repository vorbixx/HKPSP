#pragma once
// Arena gates driven by their own PlayMaker FSMs (BG Control, and Control on the Prayer gate), compiled to HFT1 by
// tools/psp/export_gate_fsms.py with the action decoder of the public HK3DS (github.com/silviognotti/HK3DS, MIT
// License, Copyright (c) 2026 the HK3DS contributors). File battle-gate-fsms.bin: HGF1, u32 n, u32 owner[n]
// (FSM i belongs to gate object owner[i]), then the HFT1 table. A room without the file has no FSM gates.
#include "fsm_table.hpp"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace hk3ds {

class SceneGateFsms {
public:
    using PlayerBool = bool (*)(const char* name, void* context);
    struct Gate {
        unsigned owner = 0;
        // Every Battle Gate collider component is enabled in the scene until an FSM action changes it.
        bool collider = true, visible = true, destroyed = false;
        std::string clip;
    };

    bool load(const char* path) {
        clear();
        FILE* f = std::fopen(path, "rb");
        if (!f) return true;
        std::vector<std::uint8_t> bytes;
        std::uint8_t buffer[4096];
        for (std::size_t n; (n = std::fread(buffer, 1, sizeof buffer, f)) > 0;) bytes.insert(bytes.end(), buffer, buffer + n);
        const bool read = !std::ferror(f);
        std::fclose(f);
        return read && loadBytes(std::move(bytes));
    }
    bool loadBytes(std::vector<std::uint8_t> bytes) {
        clear();
        if (bytes.size() < 8 || std::memcmp(bytes.data(), "HGF1", 4)) return false;
        const auto u32 = [&](std::size_t o) {
            return std::uint32_t(bytes[o] | bytes[o + 1] << 8 | bytes[o + 2] << 16 | std::uint32_t(bytes[o + 3]) << 24);
        };
        const unsigned n = u32(4);
        if (n > 32 || bytes.size() < 8 + 4 * std::size_t(n)) return false;
        std::vector<unsigned> owners(n);
        for (unsigned i = 0; i < n; ++i) owners[i] = u32(8 + 4 * i);
        try {
            table_ = std::make_unique<FsmTable>(std::vector<std::uint8_t>(bytes.begin() + 8 + 4 * n, bytes.end()));
        } catch (const std::exception&) { table_.reset(); return false; }
        if (table_->fsmCount() != n) { table_.reset(); return false; }
        for (unsigned i = 0; i < n; ++i) slots_.push_back(std::make_unique<Slot>(*table_, i, owners[i], *this));
        return true;
    }
    void clear() { slots_.clear(); table_.reset(); }
    bool empty() const { return slots_.empty(); }
    std::size_t bytes() const { return table_ ? table_->bytes() : 0; }
    // Room entry: every gate FSM runs its start state (Start Closed gates shut at once; the Prayer gate reads the save).
    void start(PlayerBool playerBool = nullptr, void* context = nullptr) {
        playerBool_ = playerBool; context_ = context;
        for (auto& s : slots_) { s->gate = Gate{s->gate.owner, true, true, false, {}}; s->fsm.start(); }
    }
    // Battle Scene broadcast to every Battle Gate (BG CLOSE, BG OPEN, BG QUICK OPEN, BG DESTROY...).
    void event(const char* name) { for (auto& s : slots_) if (!s->gate.destroyed) s->fsm.send(name); }
    void update(float dt) { for (auto& s : slots_) if (!s->gate.destroyed) s->fsm.update(dt); }
    const Gate* gate(unsigned owner) const {
        for (const auto& s : slots_) if (s->gate.owner == owner) return &s->gate;
        return nullptr;
    }
    const char* state(unsigned owner) const {
        for (const auto& s : slots_) if (s->gate.owner == owner) return s->fsm.state();
        return nullptr;
    }

private:
    struct Slot final : FsmHost {
        Slot(const FsmTable& table, unsigned index, unsigned owner, SceneGateFsms& parent)
            : parent_(parent), fsm(table, index, *this) { gate.owner = owner; }
        bool action(FsmInstance&, const char* type, FsmTable::Value p) override {
            // Only actions on the gate itself change it; Close 2 shows its Slam Effect child, not the gate.
            const bool self = p.get("gameObject").get("owner").boolean();
            if (!std::strcmp(type, "SetCollider")) { if (self) gate.collider = p.get("active").boolean(); }
            else if (!std::strcmp(type, "SetMeshRenderer")) { if (self) gate.visible = p.get("active").boolean(true); }
            else if (!std::strcmp(type, "DestroySelf")) { gate.destroyed = true; gate.collider = false; gate.visible = false; }
            else if (!std::strncmp(type, "Tk2dPlayAnimation", 17)) {
                const char* c = p.get("clipName").string();
                if (c) gate.clip = c;
            }
            // Animations complete at once until gate art plays tk2d clips with events; everything else
            // (audio, particles, camera shake) is presentation the gate state does not depend on.
            return true;
        }
        bool playerBool(const char* name) override {
            return parent_.playerBool_ && parent_.playerBool_(name, parent_.context_);
        }
        SceneGateFsms& parent_;
        Gate gate;
        FsmInstance fsm;
    };
    std::unique_ptr<FsmTable> table_;
    std::vector<std::unique_ptr<Slot>> slots_;
    PlayerBool playerBool_ = nullptr;
    void* context_ = nullptr;
};

}  // namespace hk3ds
