#pragma once
// HFT1: PlayMaker FSMs from the public HK3DS object export (github.com/silviognotti/HK3DS, MIT License,
// Copyright (c) silviognotti), compiled by tools/psp/compile_fsm_table.py. The runtime follows the event and
// transition rules of their source/fsm.c, but reads fixed records and one interned string table instead of a
// resident JSON DOM (Crossroads_10: 0.41 MB against ~6.6 MB; docs/psp/best-port-plan.md section 3).
#include "text_pack.hpp"
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <string>
#include <vector>

namespace hk3ds {

class FsmTable {
public:
    struct Fsm { std::uint16_t name, start, firstState, states, firstGlobal, globals; std::uint32_t vars; };
    struct State { std::uint16_t name, firstTr, trs, firstAct, acts; };
    struct Transition { std::uint16_t event, to; };
    struct Action { std::uint16_t type; std::uint8_t enabled; std::uint32_t params; std::uint16_t id; };
    static constexpr std::uint16_t none = 0xffff;
    enum ActionId : std::uint16_t {
        ActionOther = 0, ActionBoolTest, ActionBoolAllTrue, ActionCheckAlertRange, ActionGetPosition,
        ActionCheckCanSeeHero, ActionFloatAdd, ActionGetCanSeeHero, ActionSetPosition, ActionFloatClamp
    };
    static std::uint16_t actionId(const char* type) {
        if (!type) return ActionOther;
        if (!std::strcmp(type, "BoolTest")) return ActionBoolTest;
        if (!std::strcmp(type, "BoolAllTrue")) return ActionBoolAllTrue;
        if (!std::strcmp(type, "CheckAlertRange")) return ActionCheckAlertRange;
        if (!std::strcmp(type, "GetPosition")) return ActionGetPosition;
        if (!std::strcmp(type, "CheckCanSeeHero")) return ActionCheckCanSeeHero;
        if (!std::strcmp(type, "FloatAdd")) return ActionFloatAdd;
        if (!std::strcmp(type, "GetCanSeeHero")) return ActionGetCanSeeHero;
        if (!std::strcmp(type, "SetPosition")) return ActionSetPosition;
        if (!std::strcmp(type, "FloatClamp")) return ActionFloatClamp;
        return ActionOther;
    }

    class Value {
    public:
        Value() = default;
        Value(const FsmTable* t, std::uint32_t off) : t_(t), off_(off) {}
        bool valid() const { return t_ != nullptr; }
        std::uint32_t offset() const { return off_; }
        std::uint8_t tag() const { return valid() ? t_->vb(off_) : 0; }
        // A bool field the exporter wrote as a number (Dream_Final_Boss radiant_plat ActivateGameObject activate: 1) is
        // that number != 0, as Unity serializes bools as 0/1; reading it as false kept the platforms' colliders off.
        bool boolean(bool def = false) const {
            const auto g = tag();
            return g == 2 ? true : g == 1 ? false : g == 3 || g == 4 ? number() != 0 : def;
        }
        float number(float def = 0) const {
            const auto g = tag();
            if (g == 3) { const std::uint32_t bits = t_->vu32(off_ + 1); float f; std::memcpy(&f, &bits, 4); return f; }
            if (g == 4) return float(std::int32_t(t_->vu32(off_ + 1)));
            return def;
        }
        int stringId() const { return tag() == 5 ? int(t_->vu16(off_ + 1)) : -1; }
        const char* string() const { const int id = stringId(); return id < 0 ? nullptr : t_->string(unsigned(id)); }
        unsigned size() const { const auto g = tag(); return g == 6 || g == 7 ? t_->vu16(off_ + 1) : 0; }
        // List item i (tag 6).
        Value at(unsigned i) const {
            if (tag() != 6 || i >= size()) return {};
            std::uint32_t o = off_ + 3;
            for (unsigned k = 0; k < i; ++k) o = t_->skip(o);
            return {t_, o};
        }
        // Map entry i (tag 7): key string id and value.
        int keyId(unsigned i) const {
            if (tag() != 7 || i >= size()) return -1;
            std::uint32_t o = off_ + 3;
            for (unsigned k = 0; k < i; ++k) o = t_->skip(o + 2);
            return int(t_->vu16(o));
        }
        Value item(unsigned i) const {
            if (tag() != 7 || i >= size()) return {};
            std::uint32_t o = off_ + 3;
            for (unsigned k = 0; k < i; ++k) o = t_->skip(o + 2);
            return {t_, o + 2};
        }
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
        for (auto& a : actions_) {
            a = {u16(at), byte(at + 2), u32(at + 4), ActionOther};
            a.id = actionId(string(a.type));
            at += 8;
        }
        values_ = at;
        if (std::size_t(at) + nv != bytes_.size()) throw std::runtime_error("HFT1: size mismatch");
        sorted_.resize(count_);
        for (unsigned i = 0; i < count_; ++i) sorted_[i] = std::uint16_t(i);
        // Equal strings keep their lowest id first, which is what the old linear find returned.
        std::stable_sort(sorted_.begin(), sorted_.end(), [this](std::uint16_t a, std::uint16_t b) { return std::strcmp(string(a), string(b)) < 0; });
        finished_ = find("FINISHED");
    }
    const char* string(unsigned id) const {
        if (id >= count_) throw std::runtime_error("HFT1: bad string id");
        return reinterpret_cast<const char*>(bytes_.data() + blob_ + u32(strings_ + 4 * id));
    }
    // Binary search over a name-sorted id index (built once per table): the linear scan cost 44% of the
    // Shaman temple FSM update (PPSSPP 2026-11-30: room FSMs took the frame from 8.2 ms to 15.4 ms).
    int find(const char* text) const {
        if (!text) return -1;
        std::size_t lo = 0, hi = sorted_.size();
        while (lo < hi) {
            const std::size_t mid = (lo + hi) / 2;
            const int c = std::strcmp(string(sorted_[mid]), text);
            if (!c) return int(sorted_[mid]);
            if (c < 0) lo = mid + 1; else hi = mid;
        }
        return -1;
    }
    int findFsm(const char* name, unsigned nth = 0) const {
        for (unsigned i = 0; i < fsms_.size(); ++i)
            if (!std::strcmp(string(fsms_[i].name), name) && nth-- == 0) return int(i);
        return -1;
    }
    unsigned fsmCount() const { return unsigned(fsms_.size()); }
    const Fsm& fsm(unsigned i) const { return fsms_.at(i); }
    bool restartOnEnable(unsigned i) const { return (fsms_.at(i).vars & 0x80000000u) != 0; }
    static std::uint32_t variablesOffset(const Fsm& f) { return f.vars & 0x7fffffffu; }
    const State& state(unsigned i) const { return states_.at(i); }
    const Transition& transition(unsigned i) const { return trans_.at(i); }
    const Action& action(unsigned i) const { return actions_.at(i); }
    Value value(std::uint32_t off) const { return {this, off}; }
    int finished() const { return finished_; }
    unsigned stringCount() const { return count_; }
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
    std::vector<std::uint16_t> sorted_;
    int finished_ = -1;
};

class FsmInstance;
struct FsmHost {
    virtual ~FsmHost() = default;
    virtual void exitState() {}
    virtual bool canRun() const { return true; }
    // One action the runtime does not run itself. Return false while it is still running; the host then calls
    // FsmInstance::finishAction, with the event the action ends with if it has one. An action with everyFrame set
    // that returns true is called again every update.
    virtual bool action(FsmInstance& fsm, const char* type, FsmTable::Value params) = 0;
    virtual bool action(FsmInstance& fsm, const char* type, FsmTable::Value params, std::uint16_t typeId) {
        (void)typeId; return action(fsm, type, params);
    }
    // PlayerData reads and writes (PlayerDataBoolTest, Get/SetPlayerDataBool/Int); unknown names read 0/false.
    virtual bool playerBool(const char* /*name*/) { return false; }
    virtual int playerInt(const char* /*name*/) { return 0; }
    virtual void setPlayerBool(const char* /*name*/, bool /*value*/) {}
    virtual void setPlayerInt(const char* /*name*/, int /*value*/) {}
    virtual void setPlayerString(const char* /*name*/, const char* /*value*/) {}
    virtual float playerFloat(const char* /*name*/) { return 0; }
    virtual void setPlayerFloat(const char* /*name*/, float /*value*/) {}
    // A GameObject variable that is unset or not declared in this FSM (PlayMaker globals such as Hero).
    virtual std::uint32_t globalObject(const char* /*name*/) { return 0; }
    // World position of an object handle (GetPosition semantics: the hero's feet centre); false when unknown.
    virtual bool objectPosition(std::uint32_t /*go*/, float& /*x*/, float& /*y*/) { return false; }
#ifndef __PSP__
    virtual void observeDispatch(const FsmInstance&, const char*) {}
#endif
};

// One running FSM. Variables are typed like in PlayMaker (bool, int, float, string, GameObject); a GameObject
// variable holds a host object handle. Logic, variable and PlayerData actions run here, so every room shares them;
// actions on objects, the hero, dialogue and input go to the host.
class FsmInstance {
public:
    // vector3 ('3'): x in f; colour ('c'): r, g, b, a in f, y, z, w.
    struct Var { std::uint16_t name; char type; std::int32_t i; float f; float y = 0, z = 0, w = 0; std::uint32_t asset = 0; };
    static constexpr int pending = -2;

    FsmInstance(const FsmTable& table, unsigned fsm, FsmHost& host) : t_(table), f_(table.fsm(fsm)), host_(host) { reset(); }
    // Unity draws from one global Random; each FSM here keeps its own generator, so the owner seeds it: identical FSMs
    // (Crossroads_04's seven Gruzzer Bouncer Controls) no longer draw the same angles in the same frame.
    void setOwner(std::uint32_t owner) { owner_ = owner; rng_ = 0x2545f491u ^ (owner * 2654435761u); }
    std::uint32_t owner() const { return owner_; }
    const char* name() const { return t_.string(f_.name); }
    // keepVariables: the host already reset and seeded variables (resetVariables, then e.g. a saved Activated).
    void start(bool keepVariables = false) { stopped_ = false; if (!keepVariables) reset(); enter(f_.start, 0); }
    void resetVariables() { reset(); }
    bool send(const char* event) { const int id = t_.find(event); return id >= 0 && sendId(id); }
    bool sendId(int id) { lastEvent_ = id; return transit(id, 0); }
    int lastEvent() const { return lastEvent_; }
    const char* stateName(unsigned s) const { return s < f_.states ? t_.string(t_.state(f_.firstState + s).name) : ""; }
    // The current state (or a global transition) has a transition on `event` right now.
    bool handlesNow(const char* event) const {
        const int e = t_.find(event);
        if (e < 0) return false;
        for (unsigned i = 0; i < f_.globals; ++i) if (t_.transition(f_.firstGlobal + i).event == e) return true;
        const auto& st = t_.state(f_.firstState + cur_);
        for (unsigned i = 0; i < st.trs; ++i) if (t_.transition(st.firstTr + i).event == e) return true;
        return false;
    }
    // The current state is a dead end the FSM moved into (no own transitions, not the start state): Grimm's Send
    // NPC Event after his special death. The autofight check counts such an owner at hp <= 0 as finished.
    bool atDeadEnd() const { return cur_ != f_.start && t_.state(f_.firstState + cur_).trs == 0; }
    unsigned stateCount() const { return f_.states; }
#ifndef __PSP__
    bool hasAction(const char* type) const {  // check runs: any state holds this enabled action
        for (unsigned i = 0; i < f_.states; ++i) {
            const auto& st = t_.state(f_.firstState + i);
            for (unsigned k = 0; k < st.acts; ++k)
                if (t_.action(st.firstAct + k).enabled && !std::strcmp(t_.string(t_.action(st.firstAct + k).type), type)) return true;
        }
        return false;
    }
#endif
    void finishAction(const char* event = nullptr) {
        if (pending_) --pending_;
        if (event && send(event)) return;
        if (!pending_ && repeat_.empty() && fixed_.empty()) transit(t_.finished(), 0);
    }
    // The state only waits for an event: update() would do nothing but keep the time.
    bool idle() const { return next_ == -1 && waits_.empty() && repeat_.empty(); }
    void idleStep(float dt) { dt_ = dt; stateElapsed_ += dt; }
    void update(float dt) {
        dt_ = dt;
        stateElapsed_ += dt;
        const unsigned gen = gen_;
        if (next_ != -1) {
            const int e = next_; next_ = -1; if (pending_) --pending_;
            if ((e >= 0 && transit(e, 0)) || gen != gen_) return;
            if (!pending_ && repeat_.empty() && fixed_.empty()) { transit(t_.finished(), 0); return; }
        }
        for (std::size_t i = 0; i < waits_.size();) {
            waits_[i].first -= dt;
            if (waits_[i].first > 0) { ++i; continue; }
            const int e = waits_[i].second;
            waits_.erase(waits_.begin() + std::ptrdiff_t(i));
            if (pending_) --pending_;
            if (e >= 0 && transit(e, 0)) return;
            if (!pending_ && repeat_.empty() && fixed_.empty()) { transit(t_.finished(), 0); return; }
        }
        int repeatEvent = -1;
        for (std::size_t i = 0; i < repeat_.size(); ++i) {
            const unsigned action = repeat_[i];
            // BoolTest.OnUpdate (Assembly-CSharp IL, RVA 0x155015): Fsm.Event(boolVariable ? isTrue : isFalse) every
            // frame, with no change check (BoolChanged is the action that keeps a previousValue).
            const int e = run(action);
            if (gen != gen_) return;
            if (e >= 0) repeatEvent = e;
        }
        if (repeatEvent >= 0 && transit(repeatEvent, 0)) return;
    }
    // One FixedUpdate step (the host's 0.02 s physics clock): the state's everyFrame actions that run in
    // OnFixedUpdate instead of OnUpdate (fixedRepeat), in action order. Time.deltaTime there is the fixed step.
    bool hasFixedActions() const { return !fixed_.empty(); }
    void fixedUpdate(float step) {
        if (fixed_.empty()) return;
        const float frameDt = dt_; dt_ = step;
        const unsigned gen = gen_;
        for (std::size_t i = 0; i < fixed_.size(); ++i) {
            const int e = run(fixed_[i]);
            if (gen != gen_) return;
            if (e >= 0 && transit(e, 0)) return;
        }
        dt_ = frameDt;
    }
    // Decompiled (Assembly-CSharp IL, 2026-12-11): SetVelocity2d repeats in OnFixedUpdate only (Awake sets
    // HandleFixedUpdate; no OnUpdate). FloatMultiplyV2 / FloatAddV2 / FloatDivideV2 with fixedUpdate set skip OnUpdate
    // (brtrue fixedUpdate) and repeat in OnFixedUpdate (brfalse fixedUpdate). OnEnter runs each once either way.
    static bool fixedRepeat(const char* type, FsmTable::Value p) {
        if (!std::strcmp(type, "SetVelocity2d") || !std::strcmp(type, "GhostMovement")) return true;
        return (!std::strcmp(type, "FloatMultiplyV2") || !std::strcmp(type, "FloatAddV2") || !std::strcmp(type, "FloatDivideV2")) &&
               p.get("fixedUpdate").boolean();
    }
    // Some state has an action that can repeat in FixedUpdate.
    bool mayRepeatFixed() const {
        for (unsigned s = 0; s < f_.states; ++s) {
            const auto& st = t_.state(f_.firstState + s);
            for (unsigned a = 0; a < st.acts; ++a) {
                const auto& action = t_.action(st.firstAct + a);
                if (fixedRepeat(t_.string(action.type), t_.value(action.params))) return true;
            }
        }
        return false;
    }
    const char* state() const { return t_.string(t_.state(f_.firstState + cur_).name); }    std::string stateActionTypes() const {
        const auto& st = t_.state(f_.firstState + cur_);
        std::string result;
        for (unsigned i = 0; i < st.acts; ++i) {
            const auto& action = t_.action(st.firstAct + i);
            if (!action.enabled) continue;
            if (!result.empty()) result.push_back(',');
            result += t_.string(action.type);
        }
        return result;
    }
    bool stateSetsHorizontalVelocity() const {
        const auto& st = t_.state(f_.firstState + cur_);
        for (unsigned i = 0; i < st.acts; ++i) {
            const auto& action = t_.action(st.firstAct + i);
            if (!action.enabled) continue;
            const char* type = t_.string(action.type);
            if (std::strcmp(type, "SetVelocity2d") && std::strcmp(type, "SetVelocity")) continue;
            const auto p = t_.value(action.params);
            if (object(p.get("gameObject")) == owner_ && (given(p.get("x")) || given(p.get("vector")))) return true;
        }
        return false;
    }
    int stateWalkFacingConvention() const {
        const auto& st = t_.state(f_.firstState + cur_);
        int convention = 0;
        for (unsigned i = 0; i < st.acts; ++i) {
            const auto& action = t_.action(st.firstAct + i);
            if (!action.enabled || std::strcmp(t_.string(action.type), "WalkLeftRight")) continue;
            const auto p = t_.value(action.params);
            if (object(p.get("gameObject")) != owner_) continue;
            const int next = p.get("spriteFacesLeft").boolean() ? -1 : 1;
            if (convention && convention != next) return 0;
            convention = next;
        }
        return convention;
    }
    float stateTimeout() const {
        float timeout = -1.f;
        const auto& st = t_.state(f_.firstState + cur_);
        // Only a sole FINISHED transition and a sole wait action give a
        // bound without assuming how other actions or external events finish.
        if (f_.globals || st.trs != 1 || t_.transition(st.firstTr).event != t_.finished()) return -1.f;
        unsigned enabled = 0;
        for (unsigned i = 0; i < st.acts; ++i) {
            const auto& action = t_.action(st.firstAct + i);
            if (!action.enabled) continue;
            if (++enabled > 1) return -1.f;
            const char* type = t_.string(action.type);
            const auto params = t_.value(action.params);
            float bound = -1.f;
            if (!std::strcmp(type, "Wait")) bound = num(params.get("time"));
            else if (!std::strcmp(type, "RandomWait")) bound = num(params.get("max"));
            const int event = eventId(params.get("finishEvent"));
            if (event >= 0 && event != t_.finished()) return -1.f;
            if (bound >= 0.f && bound > timeout) timeout = bound;
        }
        return timeout;
    }
    // The owner was destroyed (DestroySelf/DestroyObject): the FSM ends at once, the rest of its state does not run.
    void stop() { host_.exitState(); stopped_ = true; ++gen_; waits_.clear(); repeat_.clear(); fixed_.clear(); next_ = -1; pending_ = 0; }
    void suspend(bool exitState, bool keepActions = false) {
        if (exitState && gen_) host_.exitState();
        if (exitState) stopped_ = true;
        const bool entering = entering_ && entering_ == gen_;
        ++gen_;
        // Switched off by an action of the state being entered: enter() still runs that state's other actions.
        tail_ = entering ? gen_ : 0;
        if (!keepActions) { waits_.clear(); repeat_.clear(); fixed_.clear(); next_ = -1; pending_ = 0; }
    }
    bool stopped() const { return stopped_; }
    bool restartOnEnable() const { return (f_.vars & 0x80000000u) != 0; }
    // Bumped on every state entry: hosts drop listeners an older state registered.
    unsigned generation() const { return gen_; }
    float stateElapsed() const { return stateElapsed_; }
    unsigned stateIndex() const { return cur_; }
    // How many times the named state was entered since the FSM was created (every entry, also one that leaves the
    // state again in the same step: actions, then FINISHED). Native bridges compare it with the count they last saw,
    // instead of reading state() after the step, which never shows such a state. 0 for an unknown name.
    unsigned entries(const char* stateName) const {
        if (!stateName) return 0;
        for (unsigned s = 0; s < f_.states && s < entries_.size(); ++s)
            if (!std::strcmp(t_.string(t_.state(f_.firstState + s).name), stateName)) return entries_[s];
        return 0;
    }

    // Variables by name (tests, hosts).
    bool boolVar(const char* name) const { const auto* v = var(t_.find(name)); return v && v->i != 0; }
    int intVar(const char* name) const { const auto* v = var(t_.find(name)); return v ? (v->type == 'f' ? int(v->f) : v->i) : 0; }
    float floatVar(const char* name) const { const auto* v = var(t_.find(name)); return v ? (v->type == 'f' ? v->f : float(v->i)) : 0; }
    void setBool(const char* name, bool value) {
        auto* v = var(t_.find(name));
        if (!v) throw std::runtime_error("HFT1: unknown variable");
        v->i = value;
    }
    Var* variable(const char* name) { return name ? var(t_.find(name)) : nullptr; }
    Var* variableById(int id) { return var(id); }
    const Var* variable(const char* name) const { return name ? var(t_.find(name)) : nullptr; }
    void setObjectVar(const char* name, std::uint32_t object) {
        const int id = t_.find(name);
        if (auto* v = var(id)) { v->i = std::int32_t(object); v->asset = 0; }
        else setDynamicObject(name, object);
    }
    FsmTable::Value assetRef(FsmTable::Value operand) const {
        if (!operand.get("var").valid()) return operand;
        const auto* variable = ref(operand);
        return variable && variable->asset ? t_.value(variable->asset - 1) : FsmTable::Value{};
    }

    // Operands: a literal or {"var": name}. Hosts use these to read action params.
    const Var* ref(FsmTable::Value v) const { return v.tag() == 7 ? var(v.get("var").stringId()) : nullptr; }
    Var* ref(FsmTable::Value v) { return v.tag() == 7 ? var(v.get("var").stringId()) : nullptr; }
    // A bool literal counts as 0/1: SendMessage AffectedByGravity(true) read as 0 left the Knight without gravity after a bench.
    float num(FsmTable::Value v) const {
        if (v.tag() == 2) return 1;
        if (v.tag() != 7) return v.number();
        const auto* x = ref(v); return x ? (x->type == 'f' ? x->f : float(x->i)) : 0;
    }
    int integer(FsmTable::Value v) const {
        if (v.tag() != 7) return int(v.number());
        const auto* x = ref(v); return x ? (x->type == 'f' ? int(x->f) : x->i) : 0;
    }
    bool flag(FsmTable::Value v) const {
        if (v.tag() != 7) return v.boolean();
        const auto* x = ref(v); return x && (x->type == 'f' ? x->f != 0 : x->i != 0);
    }
    const char* text(FsmTable::Value v) const {
        if (v.tag() != 7) return v.string();
        const auto* x = ref(v); return x && x->type == 's' ? str(x->i) : nullptr;
    }
    // GameObject operand: {"owner": true}, {"var": name}, or {"go": prefab path id} (returned with the top bit set).
    std::uint32_t object(FsmTable::Value v) const {
        if (v.tag() != 7) return 0;
        if (v.get("owner").boolean()) return owner_;
        if (v.get("var").valid()) {
            const auto* x = ref(v);
            if (x && x->i) return std::uint32_t(x->i);
            const auto dynamic = dynamicObject(v.get("var").string());
            if (dynamic) { return dynamic; }
            const char* n = v.get("var").string();
            return n ? host_.globalObject(n) : 0;
        }
        const auto go = v.get("go");
        return go.valid() && go.tag() ? 0x80000000u | std::uint32_t(go.number()) : 0;
    }
    void store(FsmTable::Value target, float value) { if (auto* x = ref(target)) { if (x->type == 'f') x->f = value; else x->i = std::int32_t(value); } }
    void storeInt(FsmTable::Value target, int value) { if (auto* x = ref(target)) { if (x->type == 'f') x->f = float(value); else x->i = value; } }
    void storeObject(FsmTable::Value target, std::uint32_t object) {
        if (auto* x = ref(target)) { x->i = std::int32_t(object); x->asset = 0; }
        else if (target.tag() == 7) { setDynamicObject(target.get("var").string(), object); }
    }
    // Strings outside the table (an object's name from GetName) are kept per FSM after the table's own ids.
    int intern(const char* s) {
        if (!s) return -1;
        const int id = t_.find(s); if (id >= 0) return id;
        const unsigned n = t_.stringCount();
        for (std::size_t k = 0; k < extra_.size(); ++k) if (extra_[k] == s) return int(n + k);
        extra_.push_back(s); return int(n + extra_.size() - 1);
    }
    void storeString(FsmTable::Value target, const char* s) { if (auto* x = ref(target)) x->i = intern(s); }
    // Vector3 operand: a vector3 variable, a literal [x, y, z] or {x, y, z}; false when unset ({"none": true}).
    bool vec(FsmTable::Value v, float& x, float& y, float& z) const {
        if (const auto* r = ref(v)) { if (r->type != '3') return false; x = r->f; y = r->y; z = r->z; return true; }
        return literalVec(v, x, y, z);
    }
    void storeVec(FsmTable::Value target, float x, float y, float z) { if (auto* r = ref(target)) if (r->type == '3') { r->f = x; r->y = y; r->z = z; } }
    static bool given(FsmTable::Value v) { return v.valid() && v.tag() != 0 && !(v.tag() == 7 && v.get("none").boolean()); }
    float deltaTime() const { return dt_; }
    int eventId(FsmTable::Value v) const { return v.tag() == 7 ? v.get("event").stringId() : v.stringId(); }
    const FsmTable& table() const { return t_; }
    const FsmTable::Fsm& definition() const { return f_; }

    // The FSM's own random stream, for host actions that draw from it (FlingObjectsFromGlobalPool counts).
    std::uint32_t draw() { return random(); }
    // Text of a string id of this FSM (its table or its own interned strings): GetFsmString reads another FSM's.
    const char* stringOf(int id) const { return str(id); }
private:
    const char* str(int id) const {
        if (id < 0) return nullptr;
        const unsigned n = t_.stringCount(), k = unsigned(id);
        return k < n ? t_.string(k) : k - n < extra_.size() ? extra_[k - n].c_str() : nullptr;
    }
    static bool literalVec(FsmTable::Value v, float& x, float& y, float& z) {
        if (v.tag() == 6 && v.size() >= 2) { x = v.at(0).number(); y = v.at(1).number(); z = v.size() > 2 ? v.at(2).number() : 0; return true; }
        if (v.tag() == 7 && v.get("x").valid()) { x = v.get("x").number(); y = v.get("y").number(); z = v.get("z").number(); return true; }
        return false;
    }
    const Var* var(int id) const { if (id >= 0) for (const auto& x : vars_) if (x.name == id) return &x; return nullptr; }
    Var* var(int id) { if (id >= 0) for (auto& x : vars_) if (x.name == id) return &x; return nullptr; }
    std::uint32_t dynamicObject(const char* name) const {
        if (!name) return 0;
        for (const auto& entry : dynamicObjects_) if (entry.first == name) return entry.second;
        return 0;
    }
    void setDynamicObject(const char* name, std::uint32_t object) {
        if (!name) return;
        for (auto& entry : dynamicObjects_) if (entry.first == name) { entry.second = object; return; }
        dynamicObjects_.push_back({name, object});
    }
    void reset() {
        stateElapsed_ = 0;
        vars_.clear(); dynamicObjects_.clear(); waits_.clear(); repeat_.clear(); fixed_.clear(); pending_ = 0; next_ = -1; cur_ = 0; prev_ = -1; lastEvent_ = -1; stopped_ = false;
        const auto v = t_.value(FsmTable::variablesOffset(f_));
        for (unsigned k = 0; k < v.size(); ++k) {
            const auto item = v.item(k), value = item.get("value");
            const char* type = item.get("type").string(); if (!type) type = "";
            Var x{std::uint16_t(v.keyId(k)), 'v', 0, 0};
            if (!std::strcmp(type, "bool")) { x.type = 'b'; x.i = value.boolean(); }
            else if (!std::strcmp(type, "int")) { x.type = 'i'; x.i = int(value.number()); }
            else if (!std::strcmp(type, "float")) { x.type = 'f'; x.f = value.number(); }
            else if (!std::strcmp(type, "string")) { x.type = 's'; x.i = value.stringId(); }
            else if (!std::strcmp(type, "vector3") || !std::strcmp(type, "vector2")) { x.type = '3'; literalVec(value, x.f, x.y, x.z); }
            else if (!std::strcmp(type, "color")) {  // exported as {r, g, b, a} (tools/psp/export_gate_fsms.py)
                x.type = 'c'; x.f = value.get("r").number(); x.y = value.get("g").number(); x.z = value.get("b").number();
                x.w = value.get("a").number();
            }
            else if (!std::strcmp(type, "gameobject") || !std::strcmp(type, "object")) {
                // A default {"go": path id} names a room object (Vengeful Spirit's "Fireball Getter", 2548); without it
                // the spell pickup activated nothing and the hero stayed frozen (PSP 2026-11-29).
                x.type = 'o';
                const auto go = value.get("go");
                // {"go", "file"}: an asset outside the scene (prefab), never a room object with the same path id.
                if (go.valid() && go.tag()) {
                    if (value.get("file").valid() || value.get("asset").valid()) x.asset = value.offset() + 1;
                    else x.i = std::int32_t(go.number());
                }
            }
            vars_.push_back(x);
        }
    }
    bool transit(int event, int depth) {
        if (event < 0 || stopped_ || !host_.canRun()) return false;
#ifndef __PSP__
        host_.observeDispatch(*this, t_.string(unsigned(event)));
#endif
        for (unsigned i = 0; i < f_.globals; ++i) {
            const auto& tr = t_.transition(f_.firstGlobal + i);
            if (tr.event == event && tr.to != FsmTable::none) { lastEvent_ = event; enter(tr.to, depth + 1); return true; }
        }
        const auto& st = t_.state(f_.firstState + cur_);
        for (unsigned i = 0; i < st.trs; ++i) {
            const auto& tr = t_.transition(st.firstTr + i);
            if (tr.event == event && tr.to != FsmTable::none) { lastEvent_ = event; enter(tr.to, depth + 1); return true; }
        }
        return false;
    }
    void enter(unsigned s, int depth) {
        // PlayMaker allows 1000 transitions per update (Fsm.MaxLoopCount; maxLoopCount 0 = default). The Soul Twister
        // (Mage) retries Select Target -> Try Again! up to 50 times in one frame: about 104 levels, which the old
        // limit of 64 threw on (Ruins1_09/23/25/30, 2026-12-07). Host: about 160 B of stack per level, so 1000
        // levels stay well inside the 1 MB PSP main thread stack.
        // Past the limit PlayMaker disables that FSM component and logs an error; the game goes on. Vespa's Appear FSM
        // loops when the hero arrives inside both of its ranges at once (Hive_05, 2026-12-25).
        if (depth > 1000) {
#ifndef __PSP__
            std::fprintf(stderr, "HFT1: transition loop in %s at %s -> %s, FSM stopped\n", name(), state(), t_.string(t_.state(f_.firstState + s).name));
#endif
            stop(); return;
        }
        // GotoPreviousState (PlayMaker): Fsm.PreviousActiveState is the state this entry leaves.
        if (gen_) host_.exitState();
        prev_ = int(cur_); depth_ = depth;
        cur_ = s; waits_.clear(); repeat_.clear(); fixed_.clear(); pending_ = 0; next_ = -1;
        if (entries_.size() < f_.states) entries_.resize(f_.states, 0u);
        if (s < entries_.size()) ++entries_[s];
        stateElapsed_ = 0;
        const unsigned gen = ++gen_;
        entering_ = gen;
        const auto& st = t_.state(f_.firstState + s);
        for (unsigned i = 0; i < st.acts; ++i) {
            const unsigned a = st.firstAct + i;
            if (!t_.action(a).enabled) continue;
            const auto& action = t_.action(a);
            const auto params = t_.value(action.params);
            const bool everyFrame = params.get("everyFrame").boolean() || params.get("everyframe").boolean() ||
                                    !std::strcmp(t_.string(action.type), "GhostMovement");
            // BoolTest.OnEnter (IL RVA 0x154FDF) sends its event at once, every-frame or not (Radiance's Arena 2 Idle
            // RAGE when Ascend Ready was set before the state was entered).
            const int event = run(a);
            if (gen != gen_) {  // the host sent this FSM an event that changed its state, or switched its object off
                if (tail_ == gen_) runTail(st, i + 1);
                return;
            }
            if (event == pending) { ++pending_; continue; }
            if (everyFrame) (fixedRepeat(t_.string(action.type), params) ? fixed_ : repeat_).push_back(a);
            if (event >= 0 && transit(event, depth)) return;
        }
        entering_ = 0;
        if (!pending_ && repeat_.empty() && fixed_.empty()) transit(t_.finished(), depth);
    }
    // FsmState.ActivateActions (PlayMaker): an action that switches the FSM's own object off stops the FSM, but only a
    // state change ends the loop, so the actions after it still run. The Traitor Lord's corpse sends itself CORPSE BLOW,
    // which switches it off, and then BOSS DEATH, which opens the room. A stopped FSM takes no events, so what the
    // actions return is dropped; an FSM that keeps its state over the switch keeps their waits and repeats too.
    template <class State> void runTail(const State& st, unsigned first) {
        const unsigned gen = gen_;
        const bool keep = !stopped_;
        for (unsigned i = first; i < st.acts && gen == gen_; ++i) {
            const unsigned a = st.firstAct + i;
            const auto& action = t_.action(a);
            if (!action.enabled) continue;
            const auto params = t_.value(action.params);
            const int event = run(a);
            if (gen != gen_) return;
            if (event == pending) ++pending_;
            else if (params.get("everyFrame").boolean() || params.get("everyframe").boolean())
                (fixedRepeat(t_.string(action.type), params) ? fixed_ : repeat_).push_back(a);
        }
        if (!keep && gen == gen_) { waits_.clear(); repeat_.clear(); fixed_.clear(); next_ = -1; pending_ = 0; }
    }
    static float pick(float a, float b, bool highest) { return highest ? (a > b ? a : b) : (a < b ? a : b); }
    int compare(float x, float y, float tolerance, FsmTable::Value p, const char* eq, const char* lt, const char* gt) const {
        const float d = x - y;
        return eventId(p.get((d <= tolerance && -d <= tolerance) ? eq : d < 0 ? lt : gt));
    }
    std::uint32_t random() { rng_ = rng_ * 1664525u + 1013904223u; return rng_ >> 8; }
    int run(unsigned index) {
        const auto& a = t_.action(index);
        const char* type = t_.string(a.type);
        const std::uint16_t typeId = a.id;
        const auto p = t_.value(a.params);
        const auto name = [&](const char* key) { const char* n = text(p.get(key)); return n ? n : ""; };
        // GotoPreviousState (decompiled): re-enter the previous active state if there is one, else finish.
        if (!std::strcmp(type, "GotoPreviousState")) { if (prev_ >= 0) enter(unsigned(prev_), depth_ + 1); return -1; }
        const auto bools = [&](const char* eq, const char* lt, const char* gt, float d, float tol) {
            if (auto* x = ref(p.get(eq))) x->i = d <= tol && -d <= tol;
            if (auto* x = ref(p.get(lt))) x->i = d < -tol;
            if (auto* x = ref(p.get(gt))) x->i = d > tol;
        };
        // Flow and timing.
        if (!std::strcmp(type, "Wait")) {
            const float time = num(p.get("time"));
            const int event = eventId(p.get("finishEvent"));
            if (time <= 0) return event;
            waits_.push_back({time, event}); return pending;
        }
        // RandomWait (decompiled): waits Random.Range(min, max) seconds, then finishEvent; at once when that is <= 0.
        if (!std::strcmp(type, "RandomWait")) {
            const float lo = num(p.get("min")), hi = num(p.get("max")), t = lo + (hi - lo) * float(random() & 0xffff) / 65536.f;
            const int e = eventId(p.get("finishEvent"));
            if (t <= 0) return e;
            waits_.push_back({t, e}); return pending;
        }
        // NextFrameEvent.OnUpdate (PlayMaker): Finish(), then Fsm.Event(sendEvent). With no event set the action still
        // finishes next frame, so the state's FINISHED fires (False Knight FalseyControl "State 4" -> Init); kNextFinish
        // marks that case.
        if (!std::strcmp(type, "NextFrameEvent")) { const int e = eventId(p.get("sendEvent")); next_ = e >= 0 ? e : kNextFinish; return pending; }
        // BoolTest (decompiled): branch on an FSM bool variable, optionally repeating every frame.
        if (typeId == FsmTable::ActionBoolTest) {
            const auto* value = ref(p.get("boolVariable"));
            return eventId(p.get(value && value->i ? "isTrue" : "isFalse"));
        }
        if (!std::strcmp(type, "GetOwner")) { storeObject(p.get("storeGameObject"), owner_); return -1; }
        if (!std::strcmp(type, "GetLastEvent")) { storeInt(p.get("storeEvent"), lastEvent_); return -1; }
        if (!std::strcmp(type, "SetGameObject")) { storeObject(p.get("variable"), object(p.get("gameObject"))); return -1; }
        if (!std::strcmp(type, "SetObjectValue")) {
            if (auto* target = ref(p.get("objectVariable"))) {
                const auto source = p.get("objectValue");
                const auto asset = assetRef(source);
                const bool external = asset.get("go").valid() && (asset.get("asset").valid() || asset.get("file").valid());
                target->i = external ? 0 : source.get("go").valid() ? std::int32_t(source.get("go").number()) : std::int32_t(object(source));
                target->asset = external ? asset.offset() + 1 : 0;
            }
            return -1;
        }
        // SendRandomEventV2 / V3 (decompiled): weighted picks until one is under its eventMax; the picked trackingInt
        // counts up and the others reset. V3 also counts misses and forces an event that reached missedMax; after 100
        // tries it sends the first event (V2 has no such guard and would spin; the same cap is used here).
        if (!std::strcmp(type, "SendRandomEventV2") || !std::strcmp(type, "SendRandomEventV3")) {
            const bool v3 = type[16] == '3';
            const auto events = p.get("events"), weights = p.get("weights"), track = p.get("trackingInts"), max = p.get("eventMax");
            const auto missed = p.get("trackingIntsMissed"), missedMax = p.get("missedMax");
            const unsigned n = events.size();
            if (!n) return -1;
            float total = 0; for (unsigned i = 0; i < n; ++i) total += num(weights.at(i));
            for (int loop = 0; loop <= 100; ++loop) {
                if (v3) {
                    for (unsigned i = 0; i < missed.size() && i < n; ++i)
                        if (integer(missed.at(i)) >= integer(missedMax.at(i))) {
                            for (unsigned j = 0; j < track.size(); ++j) { storeInt(track.at(j), 0); if (j < missed.size()) storeInt(missed.at(j), integer(missed.at(j)) + 1); }
                            storeInt(missed.at(i), 0); storeInt(track.at(i), 1);
                            return eventId(events.at(i));
                        }
                }
                if (total <= 0) break;
                float r = total * float(random() & 0xffff) / 65536.f;
                unsigned k = n - 1;
                for (unsigned i = 0; i < n; ++i) { r -= num(weights.at(i)); if (r < 0) { k = i; break; } }
                if (k < track.size() && k < max.size() && integer(track.at(k)) >= integer(max.at(k))) continue;
                const int value = k < track.size() ? integer(track.at(k)) + 1 : 1;
                for (unsigned j = 0; j < track.size(); ++j) { storeInt(track.at(j), 0); if (v3 && j < missed.size()) storeInt(missed.at(j), integer(missed.at(j)) + 1); }
                if (k < track.size()) storeInt(track.at(k), value);
                if (v3 && k < missed.size()) storeInt(missed.at(k), 0);
                return eventId(events.at(k));
            }
            return eventId(events.at(0));
        }
        // ReflectAngle (decompiled): 180 - a horizontally, -a vertically, then into (-360, 360].
        // GetAngleBetweenPoints (decompiled): atan2(p1.y - p2.y, p1.x - p2.x) in degrees, into [0, 360).
        if (!std::strcmp(type, "GetAngleBetweenPoints")) {
            float ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
            vec(p.get("point1"), ax, ay, az); vec(p.get("point2"), bx, by, bz);
            float a = std::atan2(ay - by, ax - bx) * 57.2957795f;
            while (a < 0) a += 360.f;
            store(p.get("storeAngle"), a); return -1;
        }
        // Vector3Lerp (decompiled): storeResult = Lerp(from, to, amount), amount clamped to [0, 1] (everyFrame repeats).
        if (!std::strcmp(type, "Vector3Lerp")) {
            float ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
            vec(p.get("fromVector"), ax, ay, az); vec(p.get("toVector"), bx, by, bz);
            float t = num(p.get("amount")); t = t < 0 ? 0 : t > 1 ? 1 : t;
            storeVec(p.get("storeResult"), ax + (bx - ax) * t, ay + (by - ay) * t, az + (bz - az) * t); return -1;
        }
        // SelectRandomVector3 (decompiled): storeVector3 = vector3Array[GetRandomWeightedIndex(weights)].
        if (!std::strcmp(type, "SelectRandomVector3")) {
            const auto arr = p.get("vector3Array"), ws = p.get("weights");
            float total = 0; for (unsigned i = 0; i < arr.size(); ++i) total += num(ws.at(i));
            if (arr.size() && total > 0) {
                float r = total * float(random() & 0xffff) / 65536.f; unsigned k = arr.size() - 1;
                for (unsigned i = 0; i < arr.size(); ++i) { r -= num(ws.at(i)); if (r < 0) { k = i; break; } }
                float x = 0, y = 0, z = 0; vec(arr.at(k), x, y, z); storeVec(p.get("storeVector3"), x, y, z);
            }
            return -1;
        }
        // KeepFloatPositive (decompiled): floatVariable = -floatVariable when negative (everyFrame repeats).
        // FloatDivideV2 (decompiled): floatVariable /= divideBy (everyFrame repeats; fixedUpdate: on the fixed step).
        if (!std::strcmp(type, "FloatDivideV2")) { store(p.get("floatVariable"), num(p.get("floatVariable")) / num(p.get("divideBy"))); return -1; }
        if (!std::strcmp(type, "KeepFloatPositive")) {
            const float v = num(p.get("floatVariable"));
            if (v < 0) store(p.get("floatVariable"), -v);
            return -1;
        }
        if (!std::strcmp(type, "ReflectAngle")) {
            float a = num(p.get("angle"));
            if (p.get("reflectHorizontally").boolean()) a = 180.f - a;
            if (p.get("reflectVertically").boolean()) a = -a;
            while (a > 360.f) a -= 360.f;
            while (a < -360.f) a += 360.f;
            store(p.get("storeResult"), a); return -1;
        }
        if (!std::strcmp(type, "SendRandomEvent")) {
            const auto events = p.get("events"), weights = p.get("weights");
            float total = 0; for (unsigned i = 0; i < events.size(); ++i) total += num(weights.at(i));
            float r = total * float(random() & 0xffff) / 65536.f;
            for (unsigned i = 0; i < events.size(); ++i) { r -= num(weights.at(i)); if (r < 0) return eventId(events.at(i)); }
            return events.size() ? eventId(events.at(events.size() - 1)) : -1;
        }
        // An event to this FSM itself (FsmEventTarget Self), sent at once and finished; a delayed or everyFrame send and
        // other targets go to the host.
        if ((!std::strcmp(type, "SendEvent") || !std::strcmp(type, "SendEventByName")) &&
            p.get("eventTarget").get("target").number(-1) == 0 && num(p.get("delay")) < .001f &&
            !p.get("everyFrame").boolean()) {
            const auto e = p.get("sendEvent");
            if (e.tag() == 7 && e.get("event").valid()) return eventId(e);
            const char* n = text(e); return n ? t_.find(n) : -1;
        }
        // Bool logic.
        if (!std::strcmp(type, "GameObjectCompare")) {
            const auto left = p.get("gameObjectVariable"), right = p.get("compareTo");
            const auto first = assetRef(left), second = assetRef(right);
            const char* firstFile = first.get("asset").string();
            const char* secondFile = second.get("asset").string();
            const bool equal = firstFile || secondFile
                ? firstFile && secondFile && !std::strcmp(firstFile, secondFile) &&
                  first.get("go").number() == second.get("go").number()
                : object(left) == object(right);
            storeInt(p.get("storeResult"), equal);
            return eventId(p.get(equal ? "equalEvent" : "notEqualEvent"));
        }
        if (!std::strcmp(type, "SetBoolValue")) { storeInt(p.get("boolVariable"), flag(p.get("boolValue"))); return -1; }
        if (typeId == FsmTable::ActionBoolAllTrue) {
            const auto vars = p.get("boolVariables"); bool all = true;
            for (unsigned i = 0; i < vars.size(); ++i) all = all && flag(vars.at(i));
            storeInt(p.get("storeResult"), all); return all ? eventId(p.get("sendEvent")) : -1;
        }
        if (!std::strcmp(type, "BoolTestMulti")) {
            const auto vars = p.get("boolVariables"), want = p.get("boolStates"); bool match = true;
            for (unsigned i = 0; i < vars.size(); ++i) match = match && flag(vars.at(i)) == flag(want.at(i));
            storeInt(p.get("storeResult"), match); return eventId(p.get(match ? "trueEvent" : "falseEvent"));
        }
        // Int logic.
        if (!std::strcmp(type, "SetIntValue")) { storeInt(p.get("intVariable"), integer(p.get("intValue"))); return -1; }
        if (!std::strcmp(type, "IntAdd")) { storeInt(p.get("intVariable"), integer(p.get("intVariable")) + integer(p.get("add"))); return -1; }
        if (!std::strcmp(type, "IntCompare"))
            return compare(float(integer(p.get("integer1"))), float(integer(p.get("integer2"))), 0, p, "equal", "lessThan", "greaterThan");
        if (!std::strcmp(type, "IntSwitch")) {
            const int x = integer(p.get("intVariable")); const auto to = p.get("compareTo"), events = p.get("sendEvent");
            for (unsigned i = 0; i < to.size(); ++i) if (integer(to.at(i)) == x) return eventId(events.at(i));
            return -1;
        }
        if (!std::strcmp(type, "IntTestToBool")) {
            bools("equalBool", "lessThanBool", "greaterThanBool", float(integer(p.get("int1")) - integer(p.get("int2"))), 0); return -1;
        }
        // Float logic.
        if (!std::strcmp(type, "SetFloatValue")) { store(p.get("floatVariable"), num(p.get("floatValue"))); return -1; }
        // SetFloatValueV2 (decompiled): only while activeBool is none or true; everyFrame repeats it.
        if (!std::strcmp(type, "SetFloatValueV2")) {
            const auto active = p.get("activeBool");
            if (!active.valid() || active.tag() == 0 || (active.tag() == 7 && active.get("none").boolean()) || flag(active))
                store(p.get("floatVariable"), num(p.get("floatValue")));
            return -1;
        }
        if (typeId == FsmTable::ActionFloatAdd || !std::strcmp(type, "FloatSubtract")) {
            const bool add = type[5] == 'A';
            float d = num(p.get(add ? "add" : "subtract")); if (p.get("perSecond").boolean()) d *= dt_;
            store(p.get("floatVariable"), num(p.get("floatVariable")) + (add ? d : -d)); return -1;
        }
        if (!std::strcmp(type, "FloatMultiply")) { store(p.get("floatVariable"), num(p.get("floatVariable")) * num(p.get("multiplyBy"))); return -1; }
        if (!std::strcmp(type, "FloatDivide")) {
            const float d = num(p.get("divideBy")); if (d != 0) store(p.get("floatVariable"), num(p.get("floatVariable")) / d); return -1;
        }
        if (typeId == FsmTable::ActionFloatClamp) {
            const float x = num(p.get("floatVariable")), lo = num(p.get("minValue")), hi = num(p.get("maxValue"));
            store(p.get("floatVariable"), x < lo ? lo : x > hi ? hi : x); return -1;
        }
        if (!std::strcmp(type, "SetFloatToHighest") || !std::strcmp(type, "SetFloatToSmallest")) {
            store(p.get("floatVariable"), pick(num(p.get("value1")), num(p.get("value2")), type[12] == 'H')); return -1;
        }
        // FloatSignTest (decompiled): isNegative when floatValue < 0, else isPositive (everyFrame repeats).
        if (!std::strcmp(type, "FloatSignTest")) return eventId(p.get(num(p.get("floatValue")) < 0 ? "isNegative" : "isPositive"));
        if (!std::strcmp(type, "FloatCompare"))
            return compare(num(p.get("float1")), num(p.get("float2")), num(p.get("tolerance")), p, "equal", "lessThan", "greaterThan");
        if (!std::strcmp(type, "FloatTestToBool")) {
            bools("equalBool", "lessThanBool", "greaterThanBool", num(p.get("float1")) - num(p.get("float2")), num(p.get("tolerance"))); return -1;
        }
        if (!std::strcmp(type, "FloatInRange")) {
            const float x = num(p.get("floatVariable"));
            const bool in = x >= num(p.get("lowerValue")) && x <= num(p.get("upperValue"));
            storeInt(p.get("boolVariable"), in); return eventId(p.get(in ? "trueEvent" : "falseEvent"));
        }
        if (!std::strcmp(type, "FloatSwitch")) {
            const float x = num(p.get("floatVariable")); const auto below = p.get("lessThan"), events = p.get("sendEvent");
            for (unsigned i = 0; i < below.size(); ++i) if (x < num(below.at(i))) return eventId(events.at(i));
            return -1;
        }
        if (!std::strcmp(type, "RandomFloat")) {
            const float lo = num(p.get("min")), hi = num(p.get("max"));
            store(p.get("storeResult"), lo + (hi - lo) * float(random() & 0xffff) / 65535.f); return -1;
        }
        // Knight FSM actions (decompiled from Assembly-CSharp 2026-12-02, _private/fsm-inspect/decomp).
        // RandomFloatEither: Random.Range(0, 100) < 50 ? value1 : value2.
        if (!std::strcmp(type, "RandomFloatEither")) {
            store(p.get("storeResult"), num(p.get(random() % 100 < 50 ? "value1" : "value2"))); return -1;
        }
        // FloatAddV2: FloatAdd that only adds while activeBool is None or true (fixedUpdate: on the fixed step, dt_ = step).
        if (!std::strcmp(type, "FloatAddV2")) {
            const auto active = p.get("activeBool");
            if (!given(active) || flag(active)) {
                float d = num(p.get("add")); if (p.get("perSecond").boolean()) d *= dt_;
                store(p.get("floatVariable"), num(p.get("floatVariable")) + d);
            }
            return -1;
        }
        if (!std::strcmp(type, "Vector3AddXYZ")) {
            float x, y, z;
            if (vec(p.get("vector3Variable"), x, y, z)) {
                const float k = p.get("perSecond").boolean() ? dt_ : 1;
                storeVec(p.get("vector3Variable"), x + num(p.get("addX")) * k, y + num(p.get("addY")) * k, z + num(p.get("addZ")) * k);
            }
            return -1;
        }
        if (!std::strcmp(type, "IntClamp")) {
            const int x = integer(p.get("intVariable")), lo = integer(p.get("minValue")), hi = integer(p.get("maxValue"));
            storeInt(p.get("intVariable"), x < lo ? lo : x > hi ? hi : x); return -1;
        }
        if (!std::strcmp(type, "BoolAnyTrue")) {
            const auto vars = p.get("boolVariables"); bool any = false;
            for (unsigned i = 0; i < vars.size(); ++i) any = any || flag(vars.at(i));
            storeInt(p.get("storeResult"), any); return any ? eventId(p.get("sendEvent")) : -1;
        }
        // Arithmetic, conversions and bool sets used across room, enemy and Knight FSMs (2026-12-02 audit).
        // Operation enums follow HutongGames.PlayMaker: 0 add, 1 subtract, 2 multiply, 3 divide, 4 min, 5 max.
        if (!std::strcmp(type, "IntOperator")) {
            const int a = integer(p.get("integer1")), b = integer(p.get("integer2")); int r = a;
            switch (integer(p.get("operation"))) {
            case 0: r = a + b; break; case 1: r = a - b; break; case 2: r = a * b; break;
            case 3: r = b ? a / b : a; break; case 4: r = a < b ? a : b; break; case 5: r = a > b ? a : b; break;
            }
            storeInt(p.get("storeResult"), r); return -1;
        }
        if (!std::strcmp(type, "FloatOperator")) {
            const float a = num(p.get("float1")), b = num(p.get("float2")); float r = a;
            switch (integer(p.get("operation"))) {
            case 0: r = a + b; break; case 1: r = a - b; break; case 2: r = a * b; break;
            case 3: r = b != 0 ? a / b : a; break; case 4: r = a < b ? a : b; break; case 5: r = a > b ? a : b; break;
            }
            store(p.get("storeResult"), r); return -1;
        }
        if (!std::strcmp(type, "IntAddV2")) { storeInt(p.get("intVariable"), integer(p.get("intVariable")) + integer(p.get("add"))); return -1; }
        if (!std::strcmp(type, "ConvertIntToFloat")) { store(p.get("floatVariable"), float(integer(p.get("intVariable")))); return -1; }
        if (!std::strcmp(type, "ConvertFloatToInt")) {
            // Rounding: 0 RoundDown, 1 RoundUp, 2 Nearest (Mathf.RoundToInt: halves to even).
            const float x = num(p.get("floatVariable")); const int mode = integer(p.get("rounding"));
            const int r = mode == 0 ? int(std::floor(x)) : mode == 1 ? int(std::ceil(x)) : int(std::nearbyint(x));
            storeInt(p.get("intVariable"), r); return -1;
        }
        if (!std::strcmp(type, "ConvertIntToString")) {
            char b[16]; std::snprintf(b, sizeof b, "%d", integer(p.get("intVariable"))); storeString(p.get("stringVariable"), b); return -1;
        }
        if (!std::strcmp(type, "BuildString")) {
            std::string s; const auto parts = p.get("stringParts"); const char* sep = text(p.get("separator"));
            for (unsigned i = 0; i < parts.size(); ++i) {
                if (const char* x = text(parts.at(i))) s += x;
                if (sep && (i + 1 < parts.size() || p.get("addToEnd").boolean())) s += sep;
            }
            storeString(p.get("storeResult"), s.c_str()); return -1;
        }
        if (!std::strcmp(type, "BoolNoneTrue")) {
            const auto vars = p.get("boolVariables"); bool none = true;
            for (unsigned i = 0; i < vars.size(); ++i) none = none && !flag(vars.at(i));
            storeInt(p.get("storeResult"), none); return none ? eventId(p.get("sendEvent")) : -1;
        }
        if (!std::strcmp(type, "BoolFlipEveryFrame") || !std::strcmp(type, "BoolFlip")) {
            storeInt(p.get("boolVariable"), !flag(p.get("boolVariable"))); return -1;
        }
        if (!std::strcmp(type, "RandomBool")) { storeInt(p.get("storeResult"), int(random() & 1)); return -1; }
        if (!std::strcmp(type, "WaitRandom")) {
            const float lo = num(p.get("timeMin")), hi = num(p.get("timeMax"));
            waits_.push_back({lo + (hi - lo) * float(random() & 0xffff) / 65535.f, eventId(p.get("finishEvent"))}); return pending;
        }
        if (!std::strcmp(type, "GetVector3XYZ")) {
            float x, y, z;
            if (vec(p.get("vector3Variable"), x, y, z)) { store(p.get("storeX"), x); store(p.get("storeY"), y); store(p.get("storeZ"), z); }
            return -1;
        }
        // Logging only.
        if (!std::strcmp(type, "DebugLogConsole") || !std::strcmp(type, "DebugLog") || !std::strcmp(type, "FormatString")) return -1;
        // Vector3 (BoneBench: Sit Vector, Adjust Vector).
        if (!std::strcmp(type, "SetVector3Value")) {
            float x, y, z; if (vec(p.get("vector3Value"), x, y, z)) storeVec(p.get("vector3Variable"), x, y, z); return -1;
        }
        if (!std::strcmp(type, "SetVector3XYZ")) {
            float x = 0, y = 0, z = 0;
            if (!vec(p.get("vector3Value"), x, y, z)) vec(p.get("vector3Variable"), x, y, z);
            if (given(p.get("x"))) x = num(p.get("x"));
            if (given(p.get("y"))) y = num(p.get("y"));
            if (given(p.get("z"))) z = num(p.get("z"));
            storeVec(p.get("vector3Variable"), x, y, z); return -1;
        }
        if (!std::strcmp(type, "Vector3Add")) {
            float x, y, z, ax, ay, az;
            if (vec(p.get("vector3Variable"), x, y, z) && vec(p.get("addVector"), ax, ay, az)) {
                const float k = p.get("perSecond").boolean() ? dt_ : 1;
                storeVec(p.get("vector3Variable"), x + ax * k, y + ay * k, z + az * k);
            }
            return -1;
        }
        if (!std::strcmp(type, "Vector3Multiply")) {
            float x, y, z; const float m = num(p.get("multiplyBy"));
            if (vec(p.get("vector3Variable"), x, y, z)) storeVec(p.get("vector3Variable"), x * m, y * m, z * m);
            return -1;
        }
        // Strings.
        if (!std::strcmp(type, "SetStringValue")) {
            if (auto* x = ref(p.get("stringVariable"))) { x->i = intern(text(p.get("stringValue"))); }
            return -1;
        }
        if (!std::strcmp(type, "StringCompare")) {
            const char* x = text(p.get("stringVariable")); const char* y = text(p.get("compareTo"));
            const bool eq = !std::strcmp(x ? x : "", y ? y : "");
            storeInt(p.get("storeResult"), eq); return eventId(p.get(eq ? "equalEvent" : "notEqualEvent"));
        }
        // ConvertStringToInt (decompiled): int.Parse(stringVariable) into intVariable. GetLanguageString stores a text key
        // ("@Prices/TOLL_GATE_MINES"), which is parsed as the text it stands for (toll and stag prices).
        if (!std::strcmp(type, "ConvertStringToInt")) {
            const char* t = hk3ds::text::resolve(text(p.get("stringVariable")));
            storeInt(p.get("intVariable"), t && !hk3ds::text::isKey(t) ? std::atoi(t) : 0); return -1;
        }
        // DistanceBetweenPoints (decompiled): Vector2 distance with ignoreZ; otherwise point2's z is dropped (Vector2
        // round trip) while point1 keeps its z.
        if (!std::strcmp(type, "DistanceBetweenPoints")) {
            float ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
            vec(p.get("point1"), ax, ay, az); vec(p.get("point2"), bx, by, bz);
            const float dz = p.get("ignoreZ").boolean() ? 0.f : az;
            store(p.get("distanceResult"), std::sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by) + dz * dz)); return -1;
        }
        // CheckTargetDirection (decompiled): right/left by x, above/below by y, each bool stored; events in that order.
        // [H] With several events fired, the first is taken (PlayMaker's ordering of repeated Fsm.Event not verified).
        if (!std::strcmp(type, "CheckTargetDirection")) {
            float sx, sy, tx, ty;
            if (!host_.objectPosition(object(p.get("gameObject")), sx, sy) || !host_.objectPosition(object(p.get("target")), tx, ty)) return -1;
            const bool r = sx < tx, l = sx > tx, a = sy < ty, b = sy > ty;
            storeInt(p.get("rightBool"), r); storeInt(p.get("leftBool"), l); storeInt(p.get("aboveBool"), a); storeInt(p.get("belowBool"), b);
            int e = -1;
            if (r) e = eventId(p.get("rightEvent"));
            if (l && e < 0) e = eventId(p.get("leftEvent"));
            if (a && e < 0) e = eventId(p.get("aboveEvent"));
            if (b && e < 0) e = eventId(p.get("belowEvent"));
            return e;
        }
        // PlayerDataBoolAllTrue (decompiled): trueEvent when every named PlayerData bool is set; nothing with no names.
        if (!std::strcmp(type, "PlayerDataBoolAllTrue")) {
            const auto names = p.get("stringVariables");
            if (!names.size()) return -1;
            bool all = true;
            for (unsigned k = 0; k < names.size() && all; ++k) { const char* n = text(names.at(k)); all = n && host_.playerBool(n); }
            storeInt(p.get("storeResult"), all); return eventId(p.get(all ? "trueEvent" : "falseEvent"));
        }
        // PlayerData.
        if (!std::strcmp(type, "PlayerDataBoolTest")) return eventId(p.get(host_.playerBool(name("boolName")) ? "isTrue" : "isFalse"));
        if (!std::strcmp(type, "GetPlayerDataBool")) { storeInt(p.get("storeValue"), host_.playerBool(name("boolName"))); return -1; }
        if (!std::strcmp(type, "GetPlayerDataInt")) { storeInt(p.get("storeValue"), host_.playerInt(name("intName"))); return -1; }
        if (!std::strcmp(type, "SetPlayerDataBool")) { host_.setPlayerBool(name("boolName"), flag(p.get("value"))); return -1; }
        if (!std::strcmp(type, "SetPlayerDataInt")) { host_.setPlayerInt(name("intName"), integer(p.get("value"))); return -1; }
        if (!std::strcmp(type, "SetPlayerDataString")) { host_.setPlayerString(name("stringName"), text(p.get("value"))); return -1; }
        if (!std::strcmp(type, "GetPlayerDataFloat")) { store(p.get("storeValue"), host_.playerFloat(name("floatName"))); return -1; }
        if (!std::strcmp(type, "SetPlayerDataFloat")) { host_.setPlayerFloat(name("floatName"), num(p.get("value"))); return -1; }
        if (!std::strcmp(type, "IncrementPlayerDataInt")) { host_.setPlayerInt(name("intName"), host_.playerInt(name("intName")) + 1); return -1; }
        // GameManager.IntAdd and GetPlayerDataBool(trueBool) && !GetPlayerDataBool(falseBool).
        if (!std::strcmp(type, "PlayerDataIntAdd")) { host_.setPlayerInt(name("intName"), host_.playerInt(name("intName")) + integer(p.get("amount"))); return -1; }
        if (!std::strcmp(type, "PlayerDataBoolTrueAndFalse"))
            return eventId(p.get(host_.playerBool(name("trueBool")) && !host_.playerBool(name("falseBool")) ? "isTrue" : "isFalse"));
        return host_.action(*this, type, p, typeId) ? -1 : pending;
    }
    const FsmTable& t_;
    FsmTable::Fsm f_;
    FsmHost& host_;
    unsigned cur_ = 0, pending_ = 0, gen_ = 0;
    unsigned entering_ = 0, tail_ = 0;  // generation of the state being entered; of a suspend during that entry
    int prev_ = -1, depth_ = 0;
    static constexpr int kNextFinish = -2;  // NextFrameEvent with no event: finish only
    int next_ = -1, lastEvent_ = -1;
    bool stopped_ = false;
    float dt_ = 0, stateElapsed_ = 0;
    std::uint32_t owner_ = 0, rng_ = 0x2545f491u;
    std::vector<std::pair<float, int>> waits_;
    std::vector<unsigned> repeat_, fixed_;  // everyFrame actions run in OnUpdate / OnFixedUpdate
    std::vector<unsigned> entries_;  // per state: entries counted in enter()
    std::vector<Var> vars_;
    std::vector<std::pair<std::string, std::uint32_t>> dynamicObjects_;
    std::vector<std::string> extra_;
};

}  // namespace hk3ds
