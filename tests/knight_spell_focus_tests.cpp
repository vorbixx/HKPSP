// The Knight's original Spell Control focus chain (knight-fsms.bin with Knight / Spell Control) against a stub game
// that does what the decompiled HeroController does: StartMPDrain / StopMPDrain with its drain loop (1 MP per
// drainMP_time, FOCUS COMPLETED once focusMP_amount is drained: HeroCtrl-FocusCompleted through the Knight ProxyFSM),
// AddHealth, TakeMP, SetMPCharge, CanFocus / CanCast true.
//   g++ -std=c++17 -Iinclude tests/knight_spell_focus_tests.cpp -o t && ./t knight-fsms.bin knight-objects.bin
#include "room_fsms.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

using namespace hk3ds;

static std::vector<std::uint8_t> bytes(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

struct Game : RoomFsmGame {
    RoomFsms* k = nullptr; std::uint32_t knight = 0;
    int health = 3, maxHealth = 5, mp = 99, focusAmount = 33;
    bool quickFocus = false, cast = false, castBefore = false;
    bool drain = false; float drainTime = 0, drainTimer = 0; int drained = 0;
    float drainStarted = -1, now = 0; std::vector<float> heals;
    int fireball = 0; bool wallSliding = false; int flips = 0; std::vector<float> takes; std::vector<std::pair<int, float>> spawns;
    bool spawnPrefab(int prefab, std::uint32_t) override { spawns.push_back({prefab, now}); return true; }
    int playerInt(const char* n) override {
        if (!std::strcmp(n, "fireballLevel")) return fireball;
        if (!std::strcmp(n, "health")) return health;
        if (!std::strcmp(n, "maxHealth")) return maxHealth;
        if (!std::strcmp(n, "MPCharge")) return mp;
        if (!std::strcmp(n, "focusMP_amount")) return focusAmount;
        if (!std::strcmp(n, "equippedCharm_7")) return quickFocus;
        return 0;
    }
    unsigned pressed() override { return cast && !castBefore ? unsigned(Cast) : 0u; }
    bool heldButtons(unsigned& b) override { b = cast ? unsigned(Cast) : 0u; return true; }
    static float arg(FsmInstance& f, FsmTable::Value params) {
        const auto a = params.get("parameters").at(0);
        return a.get("var").valid() ? f.num(a) : float(a.get("f").number());
    }
    bool call(const char* b, const char* m, FsmInstance& f, FsmTable::Value p) override {
        if (std::strcmp(b, "HeroController")) return false;
        if (!std::strcmp(m, "CanFocus") || !std::strcmp(m, "CanCast")) { f.store(p.get("storeResult"), 1.f); return true; }
        if (!std::strcmp(m, "StartMPDrain")) { drain = true; drainTimer = 0; drained = 0; drainTime = arg(f, p); if (drainStarted < 0) drainStarted = now; return true; }
        if (!std::strcmp(m, "StopMPDrain")) { drain = false; return true; }
        // GetState: the Knight bridge answers wallSliding / onGround from the hero (src/tutorial.cpp).
        if (!std::strcmp(m, "GetState")) {
            const char* n = p.get("parameters").at(0).get("s").string();
            f.store(p.get("storeResult"), n && !std::strcmp(n, "wallSliding") && wallSliding ? 1.f : 0.f); return true;
        }
        if (!std::strcmp(m, "AddHealth")) { health = std::min(maxHealth, health + int(arg(f, p))); heals.push_back(now); return true; }
        return true;  // SetCState, ResetQuakeDamage...: hero state the stub does not model
    }
    void heroMessage(const char* fn, float v) override {
        if (!std::strcmp(fn, "TakeMP")) { mp = std::max(0, mp - int(v)); takes.push_back(now); }
        if (!std::strcmp(fn, "SetMPCharge")) mp = int(v);
        if (!std::strcmp(fn, "FlipSprite")) ++flips;
    }
    // HeroController.Update: the MP drain loop (decompiled).
    void step(float dt) {
        now += dt; castBefore = cast;
        if (!drain) return;
        drainTimer += dt;
        while (drainTimer >= drainTime) {
            ++drained; drainTimer -= drainTime; mp = std::max(0, mp - 1);
            if (drained == focusAmount) { drained = 0; k->sendToFsm(knight, "Spell Control", "FOCUS COMPLETED"); }
        }
    }
};

int main(int argc, char** argv) {
    if (argc < 3) { std::puts("usage: knight_spell_focus_tests knight-fsms.bin knight-objects.bin"); return 2; }
    RoomFsms k;
    if (!k.loadBytes(bytes(argv[1]), bytes(argv[2]))) { std::puts("load failed"); return 2; }
    std::uint32_t knight = 0;
    for (const auto& o : k.loadedObjects()) if (!std::strcmp(o.name, "Knight") && k.fsm(o.owner, "Spell Control")) knight = o.owner;
    int failed = 0;
    const auto check = [&](bool ok, const char* text) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", text); failed += !ok; };
    check(knight != 0, "Knight / Spell Control loaded");
    if (failed) return 1;
    Game g; g.k = &k; g.knight = knight; k.start(g);
    const auto run = [&](int frames) { for (int i = 0; i < frames; ++i) { k.update(1.f / 60); g.step(1.f / 60); } };
    const auto st = [&] { return k.stateOf(knight, "Spell Control"); };
    run(30);
    std::printf("      idle: %s\n", st());
    check(!std::strcmp(st(), "Inactive"), "idle: Inactive");
    const float press = g.now; g.cast = true; run(60 * 4);
    std::printf("      held 4 s: %s, health %d, MP %d, drain %.4f s/MP from %.2f s, heals at", st(), g.health, g.mp, g.drainTime, g.drainStarted);
    for (float h : g.heals) std::printf(" %.2f", h);
    std::printf(" (press at %.2f)\n", press);
    check(g.drainStarted - press > .45f && g.drainStarted - press < .6f, "drain starts after Button Down .25 s + Focus Start .25 s");
    check(g.heals.size() == 2 && g.health == 5 && g.mp == 99 - 66, "two heals of 1 mask for 33 MP each, up to full health");
    const float perHeal = 33 * g.drainTime;
    check(g.heals.size() >= 1 && g.heals[0] - g.drainStarted > perHeal - .05f && g.heals[0] - g.drainStarted < perHeal + .1f,
          "first heal one focus (33 MP x Time Per MP Drain) after the drain starts");
    g.cast = false; run(60);
    check(!std::strcmp(st(), "Inactive"), "released after full health: back to Inactive");
    g.health = 3; g.mp = 99; g.heals.clear(); g.cast = true; run(45); g.cast = false; run(60);
    std::printf("      released early: %s, health %d, MP %d\n", st(), g.health, g.mp);
    check(g.heals.empty() && g.health == 3, "released before a focus completes: no heal");
    check(!std::strcmp(st(), "Inactive"), "and back to Inactive");
    // Tap to cast (Vengeful Spirit, fireballLevel 1): Button Down -> BUTTON UP -> Can Cast? -> Spell Choice -> Fireball.
    run(60);
    g.mp = 99; g.fireball = 1; g.spawns.clear(); g.takes.clear();
    const float tap = g.now; g.cast = true; run(3); g.cast = false; run(60 * 2);
    std::printf("      tap at %.2f: MP %d, TakeMP at", tap, g.mp);
    for (float t : g.takes) std::printf(" +%.3f", t - tap);
    std::printf(", spawns");
    for (auto& s : g.spawns) std::printf(" %d at +%.3f", s.first, s.second - tap);
    std::printf(", state %s\n", st());
    check(g.mp == 99 - 33 && g.takes.size() == 1, "tap: one cast takes 33 Soul");
    check(!g.spawns.empty(), "tap: the cast spawns its projectile prefab");
    check(g.flips == 0, "tap off a wall: no FlipSprite");
    // Cast while wall sliding: Wallside? reads GetState wallSliding and sends FlipSprite once, then the cast goes on.
    run(60);
    g.mp = 99; g.spawns.clear(); g.takes.clear(); g.wallSliding = true;
    g.cast = true; run(3); g.cast = false; run(60 * 2);
    std::printf("      wall tap: flips %d, MP %d, spawns %zu, state %s\n", g.flips, g.mp, g.spawns.size(), st());
    check(g.flips == 1, "tap while wall sliding: one FlipSprite (the spell leaves away from the wall)");
    check(g.mp == 99 - 33 && !g.spawns.empty(), "and the cast still fires");
    std::printf("%s: %d failed\n", failed ? "FAILED" : "passed", failed);
    return failed ? 1 : 0;
}
