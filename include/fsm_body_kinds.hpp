#pragma once
// Enemies with no native code: their original FSM drives one shared body (SceneEnemies::FsmBody). One row per kind;
// its SceneEnemyKind sits between CeilingDropper and GruzMother in the same order (static_assert in scene_enemies.hpp)
// and tools/psp/fsm_body_kinds.py lists the same kinds for the table builder, the bank converter and the stager.
// Adding a kind: a SceneEnemyKind before GruzMother, a row here, a row there.
namespace hk3ds {
// What the FSM does not set itself: Rigidbody2D gravity scale and the Walker component (walkSpeedL / R, clips), from
// the original prefab (Zombie Miner: Mines_02 Walker walkSpeedL -5, walkSpeedR 5, rightScale 1, gravity 1).
struct FsmBodyConfig{float gravity=0,walkL=0,walkR=0;const char* walkClip=nullptr;const char* turnClip=nullptr;};
struct FsmBodyKind{
    const char* stem;        // <stem>-anim.bin: the kind's bank, converted from its tk2d library
    const char* prefabs[2];  // scene.bin prefab names
    const char* fsms[2];     // its FSMs the game runs (kept in the room table)
    FsmBodyConfig config;
};
inline constexpr FsmBodyKind fsmBodyKinds[]={
    {"ceiling-dropper",{"Ceiling Dropper",nullptr},{"Ceiling Dropper",nullptr},{}},
    {"moss-flyer",{"Moss Flyer",nullptr},{"Moss Flyer",nullptr},{}},
    {"zombie-miner",{"Zombie Miner","Zombie Miner 1"},{"Zombie Miner",nullptr},{1,-5,5,"Run","Turn"}},
    {"spider-mini",{"Spider Mini",nullptr},{"Spider","Shoot"},{}},
    {"crystal-flyer",{"Crystal Flyer",nullptr},{"Crystal Flyer",nullptr},{}},
    // Baby Centipede (Deepnest): Centipede and Dig Decision mark it here; Attack Decision and Dig Away run too
    // (tools/psp/fsm_body_kinds.py). Rigidbody2D gravity 0.9, no Walker (Deepnest_02).
    {"baby-centipede",{"Baby Centipede",nullptr},{"Centipede","Dig Decision"},{.9f}},
    {"slash-spider",{"Slash Spider",nullptr},{"Slash Spider","Set Invincible"},{1.f}},  // Deepnest_34
    {"bee-stinger",{"Bee Stinger",nullptr},{"Bee Stinger",nullptr},{}},  // Hive_01
    {"bee-hatchling",{"Bee Hatchling Ambient",nullptr},{"Bee",nullptr},{}},  // Abyss_03_c
    {"flukeman",{"Flukeman",nullptr},{"Flukeman","Drowner"},{1.f,-3.f,3.f,"Walk",nullptr}},  // Waterways_02
    {"fluke-fly",{"Fluke Fly",nullptr},{"Fluke Fly","Hit Launch"},{}},  // Waterways_02
    {"inflater",{"Inflater",nullptr},{"Inflater",nullptr},{}},  // Waterways_01
    {"heavy-flyer",{"Mantis Heavy Flyer",nullptr},{"Heavy Flyer",nullptr},{}},  // Deepnest_43
    {"lazy-flyer",{"Lazy Flyer",nullptr},{"Lazy Flyer",nullptr},{}},  // Fungus1_26
};
inline constexpr unsigned fsmBodyKindCount=sizeof(fsmBodyKinds)/sizeof(fsmBodyKinds[0]);
}
