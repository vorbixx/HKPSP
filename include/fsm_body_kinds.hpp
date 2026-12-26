#pragma once
#include <cstring>
// Enemies with no native code: their original FSM drives one shared body (SceneEnemies::FsmBody). One row per kind;
// its SceneEnemyKind sits between CeilingDropper and GruzMother in the same order (static_assert in scene_enemies.hpp)
// and tools/psp/fsm_body_kinds.py lists the same kinds for the table builder, the bank converter and the stager.
// Adding a kind: a SceneEnemyKind before GruzMother, a row here, a row there.
namespace hk3ds {
// What the FSM does not set itself: Rigidbody2D gravity scale and the Walker component (walkSpeedL / R, clips), from
// the original prefab (Zombie Miner: Mines_02 Walker walkSpeedL -5, walkSpeedR 5, rightScale 1, gravity 1).
struct FsmBodyConfig{float gravity=0,walkL=0,walkR=0;const char* walkClip=nullptr;const char* turnClip=nullptr;bool authoredWakeTrigger=false;const char* authoredClip=nullptr;bool hasRigidbody=true;};
struct FsmBodyKind{
    const char* stem;        // <stem>-anim.bin: the kind's bank, converted from its tk2d library
    const char* prefabs[8];  // scene.bin prefab names; several bodies may share one registry kind
    const char* fsms[8];     // its FSMs the game runs (kept in the room table)
    FsmBodyConfig config;
};
// The X-macro list is the sole row source; callers may redefine FSM_BODY_KIND.
#define FSM_PREFABS(...) {__VA_ARGS__}
#define FSM_FSMS(...) {__VA_ARGS__}
#define FSM_CONFIG(...) {__VA_ARGS__}
#define FSM_BODY_KIND(stem, prefabs, fsms, config) {stem, prefabs, fsms, config},
inline constexpr FsmBodyKind fsmBodyKinds[]={
#include "fsm_body_kind_list.inc"
};
#undef FSM_BODY_KIND
#undef FSM_CONFIG
#undef FSM_FSMS
#undef FSM_PREFABS
inline constexpr unsigned fsmBodyKindCount=sizeof(fsmBodyKinds)/sizeof(fsmBodyKinds[0]);
inline constexpr unsigned fsmBodyLegacyKindCount=88;
static_assert(fsmBodyLegacyKindCount<=fsmBodyKindCount);

// Banks of pooled prefab tk2d libraries that are not an enemy kind's (tools/psp/fsm_body_kinds.py EFFECT_BANKS, same
// order): <stem>-anim.bin. SceneEnemies assigns slots through the stem-based helpers below.
inline constexpr const char* fsmEffectBanks[]={"enemy-hit-effects","false-knight-effects","hollow-knight-plume","grimmchild-1","grimmchild-2","grimmchild-3","grimmchild-4"};
inline constexpr unsigned fsmEffectBankCount=sizeof(fsmEffectBanks)/sizeof(fsmEffectBanks[0]);
inline unsigned fsmBodyBankSlot(const char* stem){
    for(unsigned i=0;i<fsmBodyKindCount;++i)if(!std::strcmp(fsmBodyKinds[i].stem,stem)){
        // Keep the 88 shipped bank slots stable; appended rows use the unused tail
        // after the effect banks so old room data and effect indices do not move.
        return i<fsmBodyLegacyKindCount?15u+i:15u+fsmBodyLegacyKindCount+fsmEffectBankCount+i-fsmBodyLegacyKindCount;
    }
    return 0;
}
inline unsigned fsmEffectBankSlot(const char* stem){
    for(unsigned i=0;i<fsmEffectBankCount;++i)if(!std::strcmp(fsmEffectBanks[i],stem))return 15u+fsmBodyLegacyKindCount+i;
    return 0;
}
// Walker component (decompiled Walker.cs) of the FsmBody kinds that have one, read from the original prefab in the
// room named in fsmBodyKinds (every placement of a kind in that room had the same values).
// sight: its lineOfSightDetector and alertRange are both set (UpdateWalking turns to face a hero it can see).
struct WalkerConfig{const char* idleClip;const char* turnClip;const char* walkClip;float edgeXAdjuster;bool preventScaleChange,preventTurn;
    float pauseTimeMin,pauseTimeMax,pauseWaitMin,pauseWaitMax;bool pauses;float rightScale;bool startInactive;int turnAfterIdlePercentage;
    float turnPause;bool waitForHeroX;float waitHeroX,walkSpeedL,walkSpeedR;bool ignoreHoles,preventTurningToFaceHero,ambush,sight;};
struct FsmBodyWalkerKind{const char* stem;WalkerConfig walker;};
inline constexpr WalkerConfig sentryWalker{"Idle","Turn","Walk",0,false,false,1,1,1,1,false,-1.15f,false,0,1,false,0,-2.4f,2.4f,false,false,false,false};
inline constexpr FsmBodyWalkerKind fsmBodyWalkers[]={
    {"colosseum-shield",{"Idle","Turn","Walk",0,false,false,.75f,1.5f,3,1.5f,true,-1,false,0,1,false,0,-2,2,false,false,false,true}},
    {"colosseum-miner",{nullptr,"Turn","Run",0,false,false,1,1,1,1,false,1,false,0,.25f,false,0,-5,5,false,false,false,false}},
    {"colosseum-mawlek",{"Body Idle","Idle Turn","Body Walk",.5f,true,false,1,3,1,3,true,-1,true,0,0,false,0,-3,3,false,true,false,false}},
    {"colosseum-worm",{"Idle","Turn","Walk",0,false,false,1,1,1,1,false,-1.15f,false,0,1,false,0,-2.4f,2.4f,false,false,false,false}},
    {"fat-fluke",{nullptr,"Turn","Crawl",2.0f,false,false,2.0f,1.5f,2.5f,4.0f,false,-1.0f,false,0,1.0f,false,0,-5,5,true,true,false,false}},
    {"brooding-mawlek",{"Body Idle","Idle Turn","Body Walk",.5f,true,false,1,3,1,3,true,-1.25f,true,0,0,false,0,-3,3,false,true,false,false}},
    {"flukeman",{"Idle",nullptr,"Walk",0.0f,false,true,2.0f,1.5f,2.5f,4.0f,true,-1.0f,false,0,1.0f,false,0.0f,-3.0f,3.0f,false,true,false,false}},
    {"royal-zombie-coward",{"Idle","Turn","Walk",0.0f,false,false,2.5f,1.5f,4.0f,1.5f,true,-1.0f,false,65,1.0f,false,0.0f,-1.5f,1.5f,false,false,false,true}},
    {"great-shield-zombie",{"Idle","Turn","Walk",0.0f,false,false,2.5f,1.5f,4.0f,1.5f,false,1.0f,false,0,1.0f,false,0.0f,-4.0f,4.0f,false,true,false,true}},
    {"garden-zombie",{"Idle","Turn","Walk",0.0f,false,false,2.5f,1.5f,4.5f,2.0f,true,-1.0f,false,0,1.0f,false,0.0f,-2.5f,2.5f,false,false,false,false}},
    {"grave-zombie",{"Idle","Turn","Walk",1.0f,false,false,2.5f,1.5f,4.0f,1.5f,true,-1.0f,false,0,1.0f,false,0.0f,-1.0f,1.0f,false,true,false,true}},
    {"bursting-zombie",{"Idle","Turn","Walk",0.0f,false,false,2.5f,1.5f,4.0f,1.5f,true,-1.0f,false,0,1.0f,false,0.0f,-1.5f,1.5f,false,false,false,false}},
    {"flip-hopper",{nullptr,"Side A Turn","Up Crawl",0.0f,false,false,2.5f,1.5f,4.5f,2.0f,false,-1.0f,false,0,1.0f,false,0.0f,-4.5f,4.5f,false,false,false,false}},
    {"zombie-fungus",{"Idle","Turn","Walk",0.0f,false,false,2.5f,1.5f,4.0f,1.5f,true,-1.0f,false,0,1.0f,false,0.0f,-2.0f,2.0f,false,false,false,true}},
    {"mossman-runner",{"Idle","Turn","Walk",0.0f,false,false,2.5f,1.5f,4.0f,1.5f,true,-1.0f,false,0,1.0f,false,0.0f,-1.5f,1.5f,false,false,false,false}},
    {"beam-miner",{"Idle","Turn","Run",0.0f,false,false,1.0f,1.0f,1.0f,1.0f,false,-1.0f,false,0,1.0f,false,0.0f,-7.0f,7.0f,false,false,false,false}},
    {"royal-zombie",{"Idle","Turn","Walk",0.0f,false,false,1.0f,1.5f,1.5f,4.0f,true,-1.0f,false,25,1.0f,false,0.0f,-1.5f,1.5f,false,false,false,false}},
    {"royal-zombie-fat",{"Idle","Turn","Walk",0.0f,false,false,1.0f,2.0f,1.5f,3.0f,true,-1.0f,false,40,1.0f,false,0.0f,-1.0f,1.0f,false,false,false,false}},
    {"spitting-zombie",{"Idle","Turn","Walk",0.0f,false,false,1.0f,1.5f,1.5f,4.0f,true,-1.0f,false,0,1.0f,false,0.0f,-1.5f,1.5f,false,false,false,false}},
    {"zombie-shield",{"Idle","Turn","Walk",0.0f,false,false,2.5f,1.5f,4.0f,1.5f,false,-1.0f,false,0,1.0f,false,0.0f,-2.0f,2.0f,false,false,false,true}},
    {"zombie-hive",{"Idle","Turn","Run",0.0f,false,false,1.5f,4.0f,1.0f,2.0f,true,-1.0f,false,50,1.0f,false,0.0f,-4.0f,4.0f,false,true,false,false}},
    {"zombie-miner",{nullptr,"Turn","Run",0.0f,false,false,1.0f,1.0f,1.0f,1.0f,false,1.0f,true,0,1.0f,false,0.0f,-5.0f,5.0f,false,false,false,false}},
    {"zombie-guard",{"Idle","Turn","Walk",0.0f,false,false,1.0f,1.0f,1.0f,1.0f,false,1.0f,false,0,1.0f,false,0.0f,-5.0f,5.0f,false,false,false,false}},
};
// Prefabs that share a walker kind's FSM but have no Walker component in the original scenes (GameObject components of
// Mines_18_boss, Crossroads_01, Crossroads_21): their FSM alone moves them. The Crystal Guardian slid about asleep.
inline bool fsmBodyWithoutWalker(const char* prefab){
    for(const char* name:{"Mega Zombie Beam Miner","Mender Bug","Zombie Guard"})
        if(prefab&&!std::strncmp(prefab,name,std::strlen(name)))return true;
    return false;
}
// Walker.startInactive per placement: of the 360 Walkers in the original levels only these three differ from the other
// placements of their prefab (Great Shield Zombie, Moss Knight, Zombie Runner).
inline bool walkerStartsInactive(const char* scene,std::uint32_t owner){
    struct Placement{const char* scene;std::uint32_t owner;};
    static constexpr Placement placements[]={{"Ruins_House_01",80},{"Fungus1_21",1839},{"Crossroads_ShamanTemple",933}};
    for(const auto& p:placements)if(p.owner==owner&&scene&&!std::strcmp(p.scene,scene))return true;
    return false;
}
inline const WalkerConfig* fsmBodyWalker(const char* stem){
    for(const auto& k:fsmBodyWalkers)if(!std::strcmp(k.stem,stem))return &k.walker;
    return nullptr;}
// Child parts drawn from the body's library (FsmBody::Part): their local scale and z, which the room table does not
// carry. False Knight New prefab (Crossroads_10 level48 transforms 48 / 45): Head scale 1 z -0.001, Death Head scale
// 0.75 z -0.0005 (both in front of the body). Other children: scale 1, z 0.
struct FsmBodyPartShape{const char* root;const char* child;float scale,z;};
inline constexpr FsmBodyPartShape fsmBodyPartShapes[]={
    {"False Knight New","Head",1.f,-.001f},
    {"False Knight New","Death Head",.75f,-.0005f},
    {"Mawlek Body","Mawlek Head",1.f,.001f},
    {"Mawlek Body","Mawlek Arm L",-1.f,.01f},
    {"Mawlek Body","Mawlek Arm R",1.f,.01f},
};
inline FsmBodyPartShape fsmBodyPartShape(const char* root,const char* child){
    for(const auto& k:fsmBodyPartShapes)if(!std::strcmp(k.root,root)&&!std::strcmp(k.child,child))return k;
    return {root,child,1.f,0.f};}
}
