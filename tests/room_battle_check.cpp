// Host check of a room's arenas on its FSM table: the hero walks into every Battle Control owner's trigger, then every
// enemy the arena counts dies (RoomFsms::enemyKilled, as the game calls it on HealthManager.Die). An arena passes when
// its gates (BG Control) leave Opened after the start and are open again (Open / Quick Open) after the last enemy.
//   g++ -std=c++17 -O1 -Iinclude tests/room_battle_check.cpp -o t && ./t room-fsms.bin room-objects.bin room-health.bin [scene]
#include "room_fsms.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
using namespace hk3ds;

namespace {
struct Game final : RoomFsmGame {
    std::map<std::string, int> pd;
    Box hero{-1000, -1000, -999.5f, -998.7f};
    Box heroBox() override { return hero; }
    int playerInt(const char* n) override { auto it = pd.find(n); return it == pd.end() ? 0 : it->second; }
    void setPlayerInt(const char* n, int v) override { pd[n] = v; }
    // Arena summons (Mosquito): the game's enemy, a handle the check kills like any counted enemy.
    unsigned made = 0;
    std::uint32_t createEnemy(const char* asset, std::uint32_t path, float, float) override {
        return asset && !std::strcmp(asset, "sharedassets27.assets") && (path == 718 || path == 795) ? 0x40000000u + made++ : 0;
    }
    bool enemyActive(std::uint32_t h, bool) override { return h >= 0x40000000u; }
    bool placeEnemy(std::uint32_t h, float, float) override { return h >= 0x40000000u; }
};
std::vector<std::uint8_t> bytes(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
}

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: room_battle_check <room-fsms.bin> <room-objects.bin> <room-health.bin> [scene]\n"); return 2; }
    const char* scene = argc > 4 ? argv[4] : "room";
    RoomFsms room;
    if (!room.load(argv[1], argv[2]) || !room.loadHealth(bytes(argv[3]))) { std::printf("FAIL %s: tables do not load\n", scene); return 1; }
    Game g;
    room.start(g);
    const auto run = [&](float s) { for (float t = 0; t < s; t += 1.f / 30) room.update(1.f / 30); };
    const auto gates = [&](std::string& out) {
        out.clear(); unsigned n = 0, open = 0;
        for (std::size_t i = 0; i < room.count(); ++i) {
            const auto& f = room.at(i);
            if (std::strcmp(f.name(), "BG Control") || !f.state()) continue;
            ++n; out += f.state(); out += ' ';
            open += !std::strcmp(f.state(), "Opened") || !std::strcmp(f.state(), "Open") || !std::strcmp(f.state(), "Quick Open");
        }
        return std::pair<unsigned, unsigned>{n, open};
    };
    run(1);
    int fails = 0, arenas = 0;
    for (std::size_t i = 0; i < room.count(); ++i) {
        const auto& f = room.at(i);
        if (std::strcmp(f.name(), "Battle Control")) continue;
        ++arenas;
        const auto* o = room.object(f.owner());
        if (!o) { std::printf("FAIL %s: arena %u has no object\n", scene, f.owner()); ++fails; continue; }
        // The arena's start trigger is its own collider (world box unless pooled): stand in its middle.
        float cx = o->x, cy = o->y;
        if (!(o->flags & 128) && o->box.right > o->box.left) { cx = (o->box.left + o->box.right) / 2; cy = (o->box.bottom + o->box.top) / 2; }
        g.hero = {cx - .25f, cy - .6f, cx + .25f, cy + .7f};
        run(2);
        // An arena started by its boss, not a trigger (Crossroads_09: the native Mawlek sends START), as the game does.
        if (f.state() && !std::strcmp(f.state(), "Detect")) { room.sendToObject(o->name, "START"); run(1); }
        std::string s0, s1;
        const auto a = gates(s0);
        const std::string started = f.state() ? f.state() : "";
        // Kill the counted enemies one at a time, 3 s apart, as a player would: killing a later wave's enemy before
        // its wave sets Battle Enemies would be undone by that SetIntValue (a summon wave appears ~1.2 s after the
        // last one ends). Stop once the arena has left its fight.
        unsigned killed = 0;
        for (int round = 0; round < 200; ++round) {
            bool any = false;
            for (const auto& l : std::vector<RoomFsms::BattleLink>(room.battleLinks()))
                if ((l.scene & ~RoomFsms::killedLink) == f.owner() && !l.notified) { room.enemyKilled(l.enemy); ++killed; any = true; break; }
            run(3);
            if (!any) break;
        }
        room.sendToObject(o->name, "BATTLE END");  // the game sends it when the native Mawlek dies
        run(14);  // Blow Wait 5.5 s + End Wait 5 s (Crossroads_09); End Wait 2 s + Drop Item 2.5 s (Fungus2_05) before BG OPEN
        const auto b = gates(s1);
        const bool ok = a.first && a.second < a.first && b.second == b.first;
        fails += !ok;
        std::printf("%s %s arena %u: started in %s, gates %u closed of %u [%s] -> %u enemies killed -> state %s, %u open [%s]\n",
                    ok ? "ok  " : "FAIL", scene, f.owner(), started.c_str(), a.first - a.second, a.first, s0.c_str(), killed,
                    f.state() ? f.state() : "", b.second, s1.c_str());
    }
    if (!arenas) std::printf("ok   %s: no arena\n", scene);
    return fails ? 1 : 0;
}
