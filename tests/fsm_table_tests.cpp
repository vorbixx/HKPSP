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
    std::printf("table %zu bytes, %u FSMs\n", table.bytes(), table.fsmCount());
    return failures ? 1 : 0;
}
