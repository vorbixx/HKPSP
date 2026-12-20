#pragma once
#include <array>
#include <cstring>
#include <initializer_list>
// Enemies with no native code: their original FSM drives one shared body (SceneEnemies::FsmBody). One row per kind;
// its SceneEnemyKind sits between CeilingDropper and GruzMother in the same order (static_assert in scene_enemies.hpp)
// and tools/psp/fsm_body_kinds.py lists the same kinds for the table builder, the bank converter and the stager.
// Adding a kind: a SceneEnemyKind before GruzMother, a row here, a row there.
namespace hk3ds {
// What the FSM does not set itself: Rigidbody2D gravity scale and the Walker component (walkSpeedL / R, clips), from
// the original prefab (Zombie Miner: Mines_02 Walker walkSpeedL -5, walkSpeedR 5, rightScale 1, gravity 1).
struct FsmBodyConfig{float gravity=0,walkL=0,walkR=0;const char* walkClip=nullptr;const char* turnClip=nullptr;bool authoredWakeTrigger=false;const char* authoredClip=nullptr;};
struct FsmBodyKind{
    const char* stem;        // <stem>-anim.bin: the kind's bank, converted from its tk2d library
    std::array<const char*,4> prefabs;  // scene.bin prefab names, including name-keyed room variants
    const char* fsms[8];     // its FSMs the game runs (kept in the room table)
    FsmBodyConfig config;
};
inline constexpr FsmBodyKind fsmBodyKinds[]={
    {"jellyfish",{"Jellyfish",nullptr},{"Jellyfish",nullptr},{}},
    {"ceiling-dropper",{"Ceiling Dropper",nullptr},{"Ceiling Dropper",nullptr},{}},
    {"moss-flyer",{"Moss Flyer",nullptr},{"Moss Flyer",nullptr},{}},
    {"zombie-miner",{"Zombie Miner","Zombie Miner 1","Zombie Myla"},{"Zombie Miner",nullptr},{1,-5,5,"Run","Turn"}},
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
    {"mines-crawler",{"Mines Crawler",nullptr},{"Mines Crawler","Hit Crystals"},{1.0f}},  // Mines Crawler, 7 rooms (Mines_11)
    {"lazer-bug",{"Crystallised Lazer Bug",nullptr},{"Laser Bug",nullptr},{}},  // Crystallised Lazer Bug, 4 rooms (Mines_05)
    {"mushroom-turret",{"Mushroom Turret",nullptr},{"Shroom Turret",nullptr},{0,0,0,nullptr,nullptr,false,"Sleep"}},  // Mushroom Turret, 8 rooms (Fungus2_03)
    {"mushroom-baby",{"Mushroom Baby",nullptr},{"Shroom Mini",nullptr},{1.0f}},  // Mushroom Baby, 6 rooms (Fungus2_05)
    {"mushroom-roller",{"Mushroom Roller",nullptr},{"Mush Roller",nullptr},{1.0f,0,0,nullptr,nullptr,false,"Sleep"}},  // Mushroom Roller, 5 rooms (Fungus2_07)
    {"mantis-flyer",{"Mantis Flyer Child",nullptr},{"Mantis Flyer",nullptr},{}},  // Mantis Flyer Child, 4 rooms (Fungus2_12)
    {"mage",{"Mage",nullptr},{"Mage",nullptr},{}},  // Mage, 7 rooms (Room_Colosseum_Gold)
    {"mage-blob",{"Mage Blob 1","Mage Blob 2"},{"Blob",nullptr},{1.0f}},  // Mage Blob 1, 5 rooms (Room_Colosseum_Gold)
    {"plant-trap",{"Plant Trap",nullptr},{"Plant Trap Control",nullptr},{}},  // Plant Trap, 7 rooms (Fungus1_01)
    {"royal-zombie-coward",{"Royal Zombie Coward",nullptr},{"Coward Swipe",nullptr},{1.0f,-1.5f,1.5f,"Walk","Turn"}},  // Royal Zombie Coward, 9 rooms (Ruins1_27)
    {"great-shield-zombie",{"Great Shield Zombie",nullptr},{"ZombieShieldControl",nullptr},{1.0f,-4.0f,4.0f,"Walk","Turn"}},  // Great Shield Zombie, 6 rooms (RestingGrounds_06)
    {"garden-zombie",{"Garden Zombie",nullptr},{"Attack",nullptr},{1.0f,-2.5f,2.5f,"Walk","Turn"}},  // Garden Zombie, 4 rooms (Deepnest_43)
    {"grave-zombie",{"Grave Zombie",nullptr},{"Attack",nullptr},{1.0f,-1.0f,1.0f,"Walk","Turn"}},  // Grave Zombie, 1 rooms (RestingGrounds_10)
    {"bursting-zombie",{"Bursting Zombie",nullptr},{"Attack",nullptr},{1.0f,-1.5f,1.5f,"Walk","Turn"}},  // Bursting Zombie, 8 rooms (Crossroads_01)
    {"flip-hopper",{"Flip Hopper",nullptr},{"Attack",nullptr},{1.0f,-4.5f,4.5f,"Up Crawl","Side A Turn"}},  // Flip Hopper, 4 rooms (Waterways_01)
    {"zombie-fungus",{"Zombie Fungus A","Zombie Fungus B"},{"Fungus Zombie Attack",nullptr},{1.0f,-2.0f,2.0f,"Walk","Turn"}},  // Zombie Fungus A, 2 rooms (Fungus2_10)
    {"mossman-runner",{"Mossman_Runner",nullptr},{"Zombie Swipe",nullptr},{1.0f,-1.5f,1.5f,"Walk","Turn"}},  // Mossman_Runner, 5 rooms (Fungus1_01)
    {"acid-flyer",{"Acid Flyer",nullptr},{"Acid Flyer","Tween"},{}},  // Acid Flyer, 1 rooms (Fungus1_09)
    {"fat-fly",{"Fat Fly",nullptr},{"Fatty Fly Attack","fat fly bounce"},{}},  // Fat Fly, 2 rooms (Fungus1_19)
    {"plant-turret",{"Plant Turret","Plant Turret Right"},{"Plant Turret",nullptr},{}},  // Plant Turret, 3 rooms (Fungus1_11)
    {"mantis-heavy",{"Mantis Heavy","Mantis Heavy Spawn","Mantis","Mantis Traitor Lord"},{"Mantis",nullptr},{1.0f}},  // Mantis Heavy variants
    {"crystal-crawler",{"Crystal Crawler",nullptr},{"Crawler","Hit Crystals"},{1.0f}},  // Crystal Crawler, 8 rooms (Mines_02)
    {"beam-miner",{"Zombie Beam Miner","Mega Zombie Beam Miner (1)","Zombie Beam Miner Rematch"},{"Beam Miner",nullptr},{1.0f,-7.0f,7.0f,"Run","Turn"}},  // Zombie Beam Miner variants
    {"royal-zombie",{"Royal Zombie 1",nullptr},{"Attack",nullptr},{1.0f,-1.5f,1.5f,"Walk","Turn"}},  // Royal Zombie 1, 9 rooms (Ruins1_27)
    {"royal-zombie-fat",{"Royal Zombie Fat",nullptr},{"Attack",nullptr},{1.0f,-1.0f,1.0f,"Walk","Turn"}},  // Royal Zombie Fat, 8 rooms (Ruins2_01)
    {"mage-balloon",{"Mage Balloon",nullptr},{"Control",nullptr},{}},  // Mage Balloon, 4 rooms (Ruins1_30)
    {"mage-knight",{"Mage Knight",nullptr},{"Mage Knight",nullptr},{1.0f}},  // Mage Knight, 3 rooms (Room_Colosseum_Gold)
    {"spitting-zombie",{"Spitting Zombie",nullptr},{"Spit",nullptr},{1.0f,-1.5f,1.5f,"Walk","Turn"}},  // Spitting Zombie, 6 rooms (Crossroads_04)
    {"bursting-bouncer",{"Bursting Bouncer",nullptr},{"Bouncer Control","Drip"},{}},  // Bursting Bouncer, 2 rooms (Crossroads_07)
    {"zombie-shield",{"Zombie Shield",nullptr},{"ZombieShieldControl",nullptr},{1.0f,-2.0f,2.0f,"Walk","Turn"}},  // Zombie Shield, 2 rooms (Crossroads_15)
    {"angry-buzzer",{"Angry Buzzer",nullptr},{"Control",nullptr},{}},  // Angry Buzzer, 11 rooms (Crossroads_01)
    {"hopper",{"Hopper",nullptr},{"Hopper",nullptr},{1.f}},  // Deepnest_East_06
    {"giant-hopper",{"Giant Hopper",nullptr},{"Hopper",nullptr},{3.f}},  // Deepnest_East_06
    {"super-spitter",{"Super Spitter",nullptr},{"spitter",nullptr},{}},  // Deepnest_East_04
    {"blow-fly",{"Blow Fly",nullptr},{"Blow Fly",nullptr},{}},  // Deepnest_East_01
    {"centipede-hatcher",{"Centipede Hatcher",nullptr},{"Centipede Hatcher",nullptr},{}},  // Deepnest_26
    {"zombie-hive",{"Zombie Hive",nullptr},{"Hive Zombie",nullptr},{0.85f,-4.f,4.f,"Run","Turn"}},  // Hive_01
    {"big-bee",{"Big Bee",nullptr},{"Big Bee",nullptr},{}},  // Hive_03
    {"mega-fat-bee",{"Mega Fat Bee","Mega Fat Bee (1)"},{"FSM","Fatty Fly Attack","Set Rage","fat fly bounce"},{}},  // Room_Colosseum_Silver
    {"lesser-mawlek",{"Lesser Mawlek",nullptr},{"Lesser Mawlek",nullptr},{1.f}},  // Abyss_17
    {"mawlek-turret",{"Mawlek Turret","Mawlek Turret Ceiling"},{"Mawlek Turret",nullptr},{}},  // Abyss_20
    // False Knight (Crossroads_10 level48): Rigidbody2D gravityScale 0 on the prefab; FalseyControl sets it.
    {"false-knight",{"False Knight New","False Knight Dream",nullptr,nullptr},{"FalseyControl","Check Health"},{}},
    {"hatcher-baby",{"Hatcher Baby Spawner","Hatcher Baby"},{"Control",nullptr},{}},
    {"aspid-mother",{"Hatcher",nullptr},{"Hatcher",nullptr},{}},
    {"gorb",{"Ghost Warrior Gorb",nullptr},{"Movement",nullptr},{}},
    {"galien",{"Ghost Warrior Galien",nullptr},{"Control",nullptr},{}},
    {"elder-hu",{"Ghost Warrior Hu",nullptr},{"Control",nullptr},{}},
    {"markoth",{"Ghost Warrior Markoth",nullptr},{"Control",nullptr},{}},
    {"marmu",{"Ghost Warrior Marmu",nullptr},{"Control",nullptr},{}},
    {"no-eyes",{"Ghost Warrior No Eyes",nullptr},{"Control",nullptr},{}},
    {"xero",{"Ghost Warrior Xero",nullptr},{"Control",nullptr},{}},
    {"massive-moss-charger",{"Mega Moss Charger",nullptr},{"Mossy Control",nullptr},{}},
    {"flukemarm",{"Fluke Mother",nullptr},{"Fluke Mother",nullptr},{}},
    {"gruz-mother",{"Giant Fly",nullptr},{"Big Fly Control","bouncer_control"},{}},
    {"brooding-mawlek",{"Mawlek Body",nullptr},{"Mawlek Control",nullptr},{0,0,0,nullptr,nullptr,true}},
    {"leaping",{"Zombie Leaper",nullptr},{"Zombie Leap",nullptr},{.8f}},
    {"zombie-guard",{"Zombie Guard",nullptr},{"Zombie Guard",nullptr},{1.f}},
    {"brawler",{"Mushroom Brawler",nullptr},{"Shroom Brawler","Slam Effects"},{1.f}},
    {"baldur",{"Roller",nullptr},{"Roller",nullptr},{1.f}},
    {"nosk",{"Mimic Spider",nullptr},{"Climb","Glob Audio","Mimic Spider","constrain_x"},{}} ,
    {"hive-knight",{"Hive Knight",nullptr},{"Control","FSM","Stun Control"},{}} ,
    {"god-tamer",{"Lobster","Lancer"},{"Control","Death Detect","Glob Audio"},{}} ,
    {"grey-prince-zote",{"Grey Prince",nullptr},{"Control"},{}} ,
    {"hollow-knight",{"Hollow Knight Boss",nullptr},{"Control","Dreamnail Reject","Phase Control","Stun Control"},{}} ,
    {"broken-vessel",{"Infected Knight",nullptr},{"FSM","IK Control","Shake Projectiles L","Shake Projectiles R","Shake Projectiles U","Shake Token Control","Spawn Balloon","Stun Control"},{}},
    {"soul-master",{"Mage Lord","Mage Lord Phase2","Dream Mage Lord","Dream Mage Lord Phase2"},{"Destroy If Defeated","Mage Lord","Mage Lord 2","Stun",nullptr},{}},
    {"crystal-guardian",{"Crystal Guardian",nullptr},{"Control","Stun Control",nullptr},{}},
    {"enraged-guardian",{"Enraged Crystal Guardian",nullptr},{"Control","Stun Control",nullptr},{}},
    {"traitor-lord",{"Traitor Lord",nullptr},{"Control","Stun Control",nullptr},{}},
    {"collector",{"Collector","Jar Collector"},{"Control",nullptr},{}},

    {"hornet-2",{"Hornet Boss 1","Hornet Boss 2"},{"Control","Stun Control",nullptr},{}},
    {"vengefly-king",{"Giant Buzzer","Giant Buzzer Col"},{"Big Buzzer","Encounter Control","FSM"},{}},
    {"grimm",{"Grimm Boss",nullptr},{"Constrain Y","Control","Stun","constrain_x"},{}}

};
inline constexpr unsigned fsmBodyKindCount=sizeof(fsmBodyKinds)/sizeof(fsmBodyKinds[0]);
// Banks of pooled prefab tk2d libraries that are not an enemy kind's (tools/psp/fsm_body_kinds.py EFFECT_BANKS, same
// order): <stem>-anim.bin. SceneEnemies slots 15 + fsmBodyKindCount on.
inline constexpr const char* fsmEffectBanks[]={"enemy-hit-effects","false-knight-effects","hollow-knight-plume"};
inline constexpr unsigned fsmEffectBankCount=sizeof(fsmEffectBanks)/sizeof(fsmEffectBanks[0]);
// Walker component (decompiled Walker.cs) of the FsmBody kinds that have one, read from the original prefab in the
// room named in fsmBodyKinds (every placement of a kind in that room had the same values).
// sight: its lineOfSightDetector and alertRange are both set (UpdateWalking turns to face a hero it can see).
struct WalkerConfig{const char* idleClip;const char* turnClip;const char* walkClip;float edgeXAdjuster;bool preventScaleChange,preventTurn;
    float pauseTimeMin,pauseTimeMax,pauseWaitMin,pauseWaitMax;bool pauses;float rightScale;bool startInactive;int turnAfterIdlePercentage;
    float turnPause;bool waitForHeroX;float waitHeroX,walkSpeedL,walkSpeedR;bool ignoreHoles,preventTurningToFaceHero,ambush,sight;};
struct FsmBodyWalkerKind{const char* stem;WalkerConfig walker;};
inline constexpr WalkerConfig sentryWalker{"Idle","Turn","Walk",0,false,false,1,1,1,1,false,-1.15f,false,0,1,false,0,-2.4f,2.4f,false,false,false,false};
inline constexpr FsmBodyWalkerKind fsmBodyWalkers[]={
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
