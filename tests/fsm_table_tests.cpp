// HFT1 runtime on the real False Knight arena gate (BG Control in Crossroads_10, from the public HK3DS export).
#include "fsm_table.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
using namespace hk3ds;
static int failures = 0;
static void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }
struct GateHost : FsmHost {
    bool collider = false; std::string clip; int pending = 0;
    bool action(FsmInstance&, const char* type, FsmTable::Value p) override {
        if (!std::strcmp(type, "SetCollider")) collider = p.get("active").boolean();
        else if (!std::strncmp(type, "Tk2dPlayAnimation", 17)) {
            const char* c = p.get("clipName").string(); clip = c ? c : "";
            if (!std::strcmp(type, "Tk2dPlayAnimationWithEvents")) { ++pending; return false; }
        }
        return true;
    }
};

static std::vector<std::uint8_t> boolTestTable() {
    const std::vector<std::string> names = {"FSM", "Start", "True", "False", "BoolTest", "SetBoolValue",
        "boolVariable", "var", "flag", "bool", "type", "value", "isTrue", "isFalse", "everyFrame", "boolValue", "TRUE", "FALSE"};
    auto sid = [&](const char* name) { for (unsigned i = 0; i < names.size(); ++i) if (names[i] == name) return i; return 0u; };
    auto u16 = [](std::vector<std::uint8_t>& out, unsigned value) { out.push_back(std::uint8_t(value)); out.push_back(std::uint8_t(value >> 8)); };
    auto u32 = [](std::vector<std::uint8_t>& out, std::uint32_t value) { for (unsigned i = 0; i < 4; ++i) out.push_back(std::uint8_t(value >> (8 * i))); };
    auto stringValue = [&](unsigned value) { std::vector<std::uint8_t> out{5}; u16(out, value); return out; };
    auto boolValue = [](bool value) { return std::vector<std::uint8_t>{std::uint8_t(value ? 2 : 1)}; };
    auto mapValue = [&](const std::vector<std::pair<unsigned, std::vector<std::uint8_t>>>& fields) {
        std::vector<std::uint8_t> out{7}; u16(out, unsigned(fields.size()));
        for (const auto& field : fields) { u16(out, field.first); out.insert(out.end(), field.second.begin(), field.second.end()); }
        return out;
    };
    auto refValue = [&] { return mapValue({{sid("var"), stringValue(sid("flag"))}}); };
    const auto vars = mapValue({{sid("flag"), mapValue({{sid("type"), stringValue(sid("bool"))},
        {sid("value"), boolValue(false)}})}});
    const auto test = mapValue({{sid("boolVariable"), refValue()}, {sid("isTrue"), stringValue(sid("TRUE"))},
        {sid("isFalse"), stringValue(sid("FALSE"))}, {sid("everyFrame"), boolValue(true)}});
    const auto set = mapValue({{sid("boolVariable"), refValue()}, {sid("boolValue"), boolValue(true)}});
    std::vector<std::uint8_t> values;
    const auto addValue = [&](const std::vector<std::uint8_t>& value) { const auto offset = std::uint32_t(values.size()); values.insert(values.end(), value.begin(), value.end()); return offset; };
    const auto varsOffset = addValue(vars), testOffset = addValue(test), setOffset = addValue(set);
    std::vector<std::uint8_t> out{'H','F','T','1'}; u32(out, 1); u32(out, names.size()); u32(out, 1); u32(out, 3); u32(out, 2); u32(out, 2); u32(out, values.size());
    std::vector<std::uint8_t> blob; std::vector<unsigned> offsets;
    for (const auto& name : names) { offsets.push_back(unsigned(blob.size())); blob.insert(blob.end(), name.begin(), name.end()); blob.push_back(0); }
    for (const auto offset : offsets) u32(out, offset);
    out.insert(out.end(), blob.begin(), blob.end()); while (out.size() % 4) out.push_back(0);
    u16(out, sid("FSM")); u16(out, 0); u16(out, 0); u16(out, 3); u16(out, 0); u16(out, 0); u32(out, varsOffset);
    u16(out, sid("Start")); u16(out, 0); u16(out, 2); u16(out, 0); u16(out, 2); u16(out, 0);
    u16(out, sid("True")); u16(out, 0); u16(out, 0); u16(out, 2); u16(out, 0); u16(out, 0);
    u16(out, sid("False")); u16(out, 0); u16(out, 0); u16(out, 2); u16(out, 0); u16(out, 0);
    u16(out, sid("TRUE")); u16(out, 1); u16(out, sid("FALSE")); u16(out, 2);
    u16(out, sid("BoolTest")); out.push_back(1); out.push_back(0); u32(out, testOffset);
    u16(out, sid("SetBoolValue")); out.push_back(1); out.push_back(0); u32(out, setOffset);
    out.insert(out.end(), values.begin(), values.end());
    return out;
}

struct BoolTestHost : FsmHost {
    int dispatches = 0;
    bool action(FsmInstance&, const char*, FsmTable::Value) override { return true; }
#ifndef __PSP__
    void observeDispatch(const FsmInstance&, const char* event) override { if (!std::strcmp(event, "TRUE")) ++dispatches; }
#endif
};

static bool boolTestEveryFrameContract() {
    // BoolTest.OnEnter (Assembly-CSharp IL): Fsm.Event(boolVariable ? isTrue : isFalse) at once, every-frame or not;
    // the event switches the state before the next action (SetBoolValue) runs. flag starts false -> False.
    FsmTable table(boolTestTable());
    BoolTestHost host;
    FsmInstance fsm(table, 0, host);
    fsm.start();
    return !std::strcmp(fsm.state(), "False") && !fsm.boolVar("flag");
}

int main(int argc, char** argv) {
    check(boolTestEveryFrameContract(), "BoolTest sends its event on entry (OnEnter), as the original action");
    if (argc < 2) return failures ? 1 : 0;
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    FsmTable table(std::move(bytes));
    if (table.findFsm("Object assignment") >= 0) {
        GateHost host;
        FsmInstance fsm(table, unsigned(table.findFsm("Object assignment")), host);
        const auto operand = table.value(table.action(table.state(0).firstAct).params).get("objectVariable");
        fsm.start();
        const auto asset = fsm.assetRef(operand);
        check(asset.get("go").number() == 111 && asset.get("asset").string() &&
              std::string(asset.get("asset").string()) == "sharedassets32.assets", "object assignment preserves asset identity");
        check(fsm.object(operand) == 0, "an external asset is not a room object");
        check(fsm.send("COPY") && fsm.assetRef(operand).get("go").number() == 222, "repeating assignment can copy a variable asset");
        check(fsm.send("CLEAR") && !fsm.assetRef(operand).valid() && fsm.object(operand) == 0, "null assignment clears both reference kinds");
        const int compareIndex = table.findFsm("Compare objects");
        if (compareIndex < 0) return 1;
        FsmInstance compare(table, unsigned(compareIndex), host);
        compare.setOwner(17);
        compare.start();
        check(compare.boolVar("empty") && !compare.boolVar("same"), "null equals null but not the owner");
        check(!compare.boolVar("distinct"), "equal path IDs in different files are distinct objects");
        compare.setObjectVar("target", 17);
        compare.update(1.f / 30);
        check(compare.boolVar("same") && !std::strcmp(compare.state(), "Done"), "repeat compares owner and routes both comparison events");
        return failures ? 1 : 0;
    }
    const int gate = table.findFsm("BG Control");
    check(gate >= 0, "arena has a BG Control FSM");
    if (gate < 0) return 1;
    GateHost host; FsmInstance fsm(table, unsigned(gate), host);
    fsm.start();
    check(!std::strcmp(fsm.state(), "Quick Close") && host.collider && host.clip == "BG Closed", "Start Closed gate shuts at once");
    fsm.update(.1f); check(!std::strcmp(fsm.state(), "Quick Close"), "waits its 0.2 s");
    fsm.update(.15f); check(!std::strcmp(fsm.state(), "Double Close"), "then Double Close");
    check(fsm.send("BG OPEN") && !std::strcmp(fsm.state(), "Open") && !host.collider && host.clip == "BG Open", "BG OPEN opens the gate and clears its collider");
    check(fsm.send("BG CLOSE") && !std::strcmp(fsm.state(), "Close 1") && host.collider && host.pending == 1, "BG CLOSE slams with the close animation running");
    fsm.finishAction("FINISHED");
    check(!std::strcmp(fsm.state(), "Close 2") && host.clip == "BG Close 2", "end of the close animation reaches Close 2");
    check(fsm.send("BG DESTROY") && !std::strcmp(fsm.state(), "Destroy"), "global BG DESTROY");
    // Battle Gate Prayer: Pause -> Check reads falseKnightDefeated; a beaten False Knight removes the gate.
    // Several room FSMs are named "Control"; the Prayer gate's is the one that starts in Pause.
    int prayer = -1;
    for (unsigned n = 0;; ++n) {
        const int i = table.findFsm("Control", n);
        if (i < 0) break;
        const auto& f = table.fsm(unsigned(i));
        if (!std::strcmp(table.string(table.state(f.firstState + f.start).name), "Pause")) { prayer = i; break; }
    }
    check(prayer >= 0, "arena has the Prayer gate Control FSM");
    if (prayer >= 0) {
        struct Save : GateHost {
            bool defeated = false;
            bool playerBool(const char* n) override { return defeated && !std::strcmp(n, "falseKnightDefeated"); }
        };
        Save fresh; FsmInstance a(table, unsigned(prayer), fresh); a.start();
        check(!std::strcmp(a.state(), "Check"), "Prayer gate stays before the fight");
        Save beaten; beaten.defeated = true; FsmInstance b(table, unsigned(prayer), beaten); b.start();
        check(!std::strcmp(b.state(), "Destroy"), "Prayer gate is gone after False Knight");
        check(a.send("BG OPEN") && !std::strcmp(a.state(), "Destroy"), "BG OPEN removes the Prayer gate");
    }
    std::printf("table %zu bytes, %u FSMs\n", table.bytes(), table.fsmCount());
    return failures ? 1 : 0;
}
