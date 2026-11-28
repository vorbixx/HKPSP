// Crossroads_10 battle gates driven by their real FSMs (tools/psp/export_gate_fsms.py --sidecar).
#include "scene_gate_fsms.hpp"
#include <cstdio>
using namespace hk3ds;
static int failures = 0;
static void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }
static bool defeated(const char* name, void* context) { return *static_cast<bool*>(context) && !std::strcmp(name, "falseKnightDefeated"); }
int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: scene_gate_fsms_tests <battle-gate-fsms.bin>\n"); return 2; }
    SceneGateFsms gates;
    check(gates.load(argv[1]) && !gates.empty(), "loads the gate FSMs of the room");
    check(SceneGateFsms{}.load("missing-battle-gate-fsms.bin"), "a room without the file has no FSM gates");
    bool beaten = false;
    gates.start(defeated, &beaten);
    const unsigned two = 563, twoB = 1324, three = 1368, plain = 1613, one = 1856, prayer = 734;
    check(gates.gate(two) && gates.gate(two)->collider && gates.gate(twoB)->collider, "Start Closed gates shut on entry");
    check(gates.gate(three) && !gates.gate(three)->collider && !gates.gate(plain)->collider && !gates.gate(one)->collider,
          "other gates start open");
    check(gates.gate(prayer) && !gates.gate(prayer)->destroyed && gates.gate(prayer)->collider && gates.gate(prayer)->visible,
          "Prayer gate stands and blocks before the fight");
    gates.update(.25f);
    gates.event("BG CLOSE");
    check(gates.gate(one)->collider && gates.gate(plain)->collider && gates.gate(three)->collider, "BG CLOSE shuts every open gate");
    check(!std::strcmp(gates.state(one), "Close 2"), "close animation ends in Close 2");
    gates.event("BG OPEN");
    check(!gates.gate(one)->collider && !gates.gate(plain)->collider && !gates.gate(two)->collider, "BG OPEN opens them");
    check(gates.gate(prayer)->destroyed, "BG OPEN removes the Prayer gate");
    SceneGateFsms after; after.load(argv[1]); beaten = true; after.start(defeated, &beaten);
    check(after.gate(prayer)->destroyed && !after.gate(prayer)->collider, "after False Knight the Prayer gate is gone on entry");
    std::printf("gate FSMs %zu bytes\n", gates.bytes());
    return failures ? 1 : 0;
}
