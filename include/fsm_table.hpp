#pragma once
// HFT1: PlayMaker FSMs from the public HK3DS object export (github.com/silviognotti/HK3DS, MIT License,
// Copyright (c) silviognotti), compiled by tools/psp/compile_fsm_table.py. The runtime follows the event and
// transition rules of their source/fsm.c, but reads fixed records and one interned string table instead of a
// resident JSON DOM (Crossroads_10: 0.41 MB against ~6.6 MB; docs/psp/best-port-plan.md section 3).
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>

namespace hk3ds {

class FsmTable {
public:
    struct Fsm { std::uint16_t name, start, firstState, states, firstGlobal, globals; std::uint32_t vars; };
    struct State { std::uint16_t name, firstTr, trs, firstAct, acts; };
    struct Transition { std::uint16_t event, to; };
    struct Action { std::uint16_t type; std::uint8_t enabled; std::uint32_t params; };
    static constexpr std::uint16_t none = 0xffff;

    class Value {
    public:
        Value() = default;
        Value(const FsmTable* t, std::uint32_t off) : t_(t), off_(off) {}
        bool valid() const { return t_ != nullptr; }
        std::uint8_t tag() const { return valid() ? t_->vb(off_) : 0; }
        bool boolean(bool def = false) const { const auto g = tag(); return g == 2 ? true : g == 1 ? false : def; }
        float number(float def = 0) const {
            const auto g = tag();
            if (g == 3) { const std::uint32_t bits = t_->vu32(off_ + 1); float f; std::memcpy(&f, &bits, 4); return f; }
            if (g == 4) return float(std::int32_t(t_->vu32(off_ + 1)));
            return def;
        }
        int stringId() const { return tag() == 5 ? int(t_->vu16(off_ + 1)) : -1; }
        const char* string() const { const int id = stringId(); return id < 0 ? nullptr : t_->string(unsigned(id)); }
        Value get(const char* key) const {
            if (tag() != 7) return {};
            const unsigned n = t_->vu16(off_ + 1);
            std::uint32_t at = off_ + 3;
            for (unsigned i = 0; i < n; ++i) {
                const unsigned k = t_->vu16(at); at += 2;
                if (!std::strcmp(t_->string(k), key)) return {t_, at};
                at = t_->skip(at);
            }
            return {};
        }
    private:
        const FsmTable* t_ = nullptr;
        std::uint32_t off_ = 0;
    };

    explicit FsmTable(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {
        if (bytes_.size() < 32 || std::memcmp(bytes_.data(), "HFT1", 4) || u32(4) != 1)
            throw std::runtime_error("HFT1: bad header");
        const std::uint32_t ns = u32(8), nf = u32(12), nst = u32(16), ntr = u32(20), na = u32(24), nv = u32(28);
        strings_ = 32; count_ = ns; blob_ = strings_ + 4 * ns;
        std::uint32_t end = blob_;
        if (ns) { end = blob_ + u32(strings_ + 4 * (ns - 1)); while (byte(end)) ++end; ++end; }
        std::uint32_t at = (end + 3) & ~3u;
        fsms_.resize(nf);
        for (auto& f : fsms_) { f = {u16(at), u16(at + 2), u16(at + 4), u16(at + 6), u16(at + 8), u16(at + 10), u32(at + 12)}; at += 16; }
        states_.resize(nst);
        for (auto& s : states_) { s = {u16(at), u16(at + 2), u16(at + 4), u16(at + 6), u16(at + 8)}; at += 12; }
        trans_.resize(ntr);
        for (auto& t : trans_) { t = {u16(at), u16(at + 2)}; at += 4; }
        actions_.resize(na);
        for (auto& a : actions_) { a = {u16(at), byte(at + 2), u32(at + 4)}; at += 8; }
        values_ = at;
        if (std::size_t(at) + nv != bytes_.size()) throw std::runtime_error("HFT1: size mismatch");
        finished_ = find("FINISHED");
    }
    const char* string(unsigned id) const {
        if (id >= count_) throw std::runtime_error("HFT1: bad string id");
        return reinterpret_cast<const char*>(bytes_.data() + blob_ + u32(strings_ + 4 * id));
    }
    int find(const char* text) const {
        for (unsigned i = 0; i < count_; ++i) if (!std::strcmp(string(i), text)) return int(i);
        return -1;
    }
    int findFsm(const char* name, unsigned nth = 0) const {
        for (unsigned i = 0; i < fsms_.size(); ++i)
            if (!std::strcmp(string(fsms_[i].name), name) && nth-- == 0) return int(i);
        return -1;
    }
    unsigned fsmCount() const { return unsigned(fsms_.size()); }
    const Fsm& fsm(unsigned i) const { return fsms_.at(i); }
    const State& state(unsigned i) const { return states_.at(i); }
    const Transition& transition(unsigned i) const { return trans_.at(i); }
    const Action& action(unsigned i) const { return actions_.at(i); }
    Value value(std::uint32_t off) const { return {this, off}; }
    int finished() const { return finished_; }
    std::size_t bytes() const { return bytes_.size(); }

private:
    std::uint8_t byte(std::uint32_t o) const { return bytes_.at(o); }
    std::uint16_t u16(std::uint32_t o) const { return std::uint16_t(byte(o) | byte(o + 1) << 8); }
    std::uint32_t u32(std::uint32_t o) const { return u16(o) | std::uint32_t(u16(o + 2)) << 16; }
    std::uint8_t vb(std::uint32_t o) const { return byte(values_ + o); }
    std::uint16_t vu16(std::uint32_t o) const { return u16(values_ + o); }
    std::uint32_t vu32(std::uint32_t o) const { return u32(values_ + o); }
    std::uint32_t skip(std::uint32_t o) const {
        switch (vb(o)) {
        case 0: case 1: case 2: return o + 1;
        case 3: case 4: return o + 5;
        case 5: return o + 3;
        case 6: { const unsigned n = vu16(o + 1); o += 3; for (unsigned i = 0; i < n; ++i) o = skip(o); return o; }
        case 7: { const unsigned n = vu16(o + 1); o += 3; for (unsigned i = 0; i < n; ++i) o = skip(o + 2); return o; }
        }
        throw std::runtime_error("HFT1: bad value tag");
    }
    std::vector<std::uint8_t> bytes_;
    std::uint32_t strings_ = 0, blob_ = 0, values_ = 0, count_ = 0;
    std::vector<Fsm> fsms_;
    std::vector<State> states_;
    std::vector<Transition> trans_;
    std::vector<Action> actions_;
    int finished_ = -1;
};

class FsmInstance;
struct FsmHost {
    virtual ~FsmHost() = default;
    // One action the runtime does not run itself. Return false while it is still running; the host then calls
    // FsmInstance::finishAction, with the event the action ends with if it has one.
    virtual bool action(FsmInstance& fsm, const char* type, FsmTable::Value params) = 0;
    // PlayerDataBoolTest reads the save (e.g. falseKnightDefeated); unknown names read false.
    virtual bool playerBool(const char* /*name*/) { return false; }
};

class FsmInstance {
public:
    FsmInstance(const FsmTable& table, unsigned fsm, FsmHost& host) : t_(table), f_(table.fsm(fsm)), host_(host) {}
    void start() { enter(f_.start, 0); }
    bool send(const char* event) { const int id = t_.find(event); return id >= 0 && transit(id, 0); }
    void finishAction(const char* event = nullptr) {
        if (pending_) --pending_;
        if (event && send(event)) return;
        if (!pending_) transit(t_.finished(), 0);
    }
    void update(float dt) {
        if (next_ >= 0) {
            const int e = next_; next_ = -1; if (pending_) --pending_;
            if (transit(e, 0)) return;
        }
        for (std::size_t i = 0; i < waits_.size();) {
            waits_[i].first -= dt;
            if (waits_[i].first > 0) { ++i; continue; }
            const int e = waits_[i].second;
            waits_.erase(waits_.begin() + std::ptrdiff_t(i));
            if (pending_) --pending_;
            if (e >= 0 && transit(e, 0)) return;
            if (!pending_) { transit(t_.finished(), 0); return; }
        }
    }
    const char* state() const { return t_.string(t_.state(f_.firstState + cur_).name); }
    bool boolVar(const char* name) const {
        for (const auto& o : overrides_) if (!std::strcmp(t_.string(o.first), name)) return o.second;
        return t_.value(f_.vars).get(name).get("value").boolean();
    }
    void setBool(const char* name, bool value) {
        const int id = t_.find(name);
        if (id < 0) throw std::runtime_error("HFT1: unknown variable");
        for (auto& o : overrides_) if (o.first == unsigned(id)) { o.second = value; return; }
        overrides_.push_back({unsigned(id), value});
    }

private:
    int eventId(FsmTable::Value v) const { return v.tag() == 7 ? v.get("event").stringId() : v.stringId(); }
    bool transit(int event, int depth) {
        if (event < 0) return false;
        for (unsigned i = 0; i < f_.globals; ++i) {
            const auto& tr = t_.transition(f_.firstGlobal + i);
            if (tr.event == event && tr.to != FsmTable::none) { enter(tr.to, depth + 1); return true; }
        }
        const auto& st = t_.state(f_.firstState + cur_);
        for (unsigned i = 0; i < st.trs; ++i) {
            const auto& tr = t_.transition(st.firstTr + i);
            if (tr.event == event && tr.to != FsmTable::none) { enter(tr.to, depth + 1); return true; }
        }
        return false;
    }
    void enter(unsigned s, int depth) {
        if (depth > 64) throw std::runtime_error("HFT1: transition loop");
        cur_ = s; waits_.clear(); pending_ = 0; next_ = -1;
        const auto& st = t_.state(f_.firstState + s);
        for (unsigned i = 0; i < st.acts; ++i) {
            const auto& a = t_.action(st.firstAct + i);
            if (!a.enabled) continue;
            const char* type = t_.string(a.type);
            const auto p = t_.value(a.params);
            int event = -1;
            if (!std::strcmp(type, "BoolTest")) {
                const char* var = p.get("boolVariable").get("var").string();
                event = eventId(p.get(boolVar(var ? var : "") ? "isTrue" : "isFalse"));
            } else if (!std::strcmp(type, "PlayerDataBoolTest")) {
                const char* name = p.get("boolName").string();
                event = eventId(p.get(host_.playerBool(name ? name : "") ? "isTrue" : "isFalse"));
            } else if (!std::strcmp(type, "Wait")) {
                waits_.push_back({p.get("time").number(), eventId(p.get("finishEvent"))}); ++pending_; continue;
            } else if (!std::strcmp(type, "NextFrameEvent")) {
                next_ = eventId(p.get("sendEvent")); ++pending_; continue;
            } else if (!std::strcmp(type, "GetOwner")) {
                continue;
            } else if (!host_.action(*this, type, p)) {
                ++pending_; continue;
            }
            if (event >= 0 && transit(event, depth)) return;
        }
        if (!pending_) transit(t_.finished(), depth);
    }
    const FsmTable& t_;
    FsmTable::Fsm f_;
    FsmHost& host_;
    unsigned cur_ = 0, pending_ = 0;
    int next_ = -1;
    std::vector<std::pair<float, int>> waits_;
    std::vector<std::pair<unsigned, bool>> overrides_;
};

}  // namespace hk3ds
