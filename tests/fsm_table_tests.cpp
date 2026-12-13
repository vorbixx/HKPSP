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
int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: fsm_table_tests <Crossroads_10.hft>\n"); return 2; }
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
