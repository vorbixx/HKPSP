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
};
inline constexpr unsigned fsmBodyKindCount=sizeof(fsmBodyKinds)/sizeof(fsmBodyKinds[0]);
}
