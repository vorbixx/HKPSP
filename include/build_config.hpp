#pragma once

// Host tests and direct make builds retain the diagnostic interfaces.
#ifndef HK3DS_DIAGNOSTICS
#define HK3DS_DIAGNOSTICS 1
#endif
namespace hk3ds {
inline constexpr bool diagnosticsEnabled=HK3DS_DIAGNOSTICS!=0;
}

// Pool capacities (fixed-size arrays in TutorialSession and its members). PSP and host keep the values the game
// was tuned with; a small-memory build (HK_SMALL_POOLS, 4 MiB RAM) takes smaller defaults sized for King's Pass.
// Each can be overridden with -D<NAME>=<n>. A room that needs more than its build allows fails like any full pool.
#ifdef HK_SMALL_POOLS
#ifndef HK3DS_POOL_AMBIENT_PARTICLES
#define HK3DS_POOL_AMBIENT_PARTICLES 64
#endif
#ifndef HK3DS_POOL_HERO_EFFECT_PARTICLES
#define HK3DS_POOL_HERO_EFFECT_PARTICLES 64
#endif
#ifndef HK3DS_POOL_ROOM_AMBIENT_PARTICLES
#define HK3DS_POOL_ROOM_AMBIENT_PARTICLES 500
#endif
#ifndef HK3DS_POOL_HERO_DEATH_PARTICLES
#define HK3DS_POOL_HERO_DEATH_PARTICLES 64
#endif
#ifndef HK3DS_POOL_GEO_COINS
#define HK3DS_POOL_GEO_COINS 32
#endif
#ifndef HK3DS_POOL_GEO_CHIPS
#define HK3DS_POOL_GEO_CHIPS 24
#endif
#ifndef HK3DS_POOL_SCENE_ENEMIES
#define HK3DS_POOL_SCENE_ENEMIES 16
#endif
#ifndef HK3DS_POOL_SCENE_ENEMIES_A
#define HK3DS_POOL_SCENE_ENEMIES_A 8
#endif
#ifndef HK3DS_POOL_SCENE_ENEMIES_B
#define HK3DS_POOL_SCENE_ENEMIES_B 8
#endif
#ifndef HK3DS_POOL_SCENE_CRAWLERS
#define HK3DS_POOL_SCENE_CRAWLERS 4
#endif
#ifndef HK3DS_POOL_SCENE_SPITTERS
#define HK3DS_POOL_SCENE_SPITTERS 2
#endif
#ifndef HK3DS_POOL_ENEMY_C
#define HK3DS_POOL_ENEMY_C 8
#endif
#ifndef HK3DS_POOL_ENEMY_C_SHOTS
#define HK3DS_POOL_ENEMY_C_SHOTS 8
#endif
#ifndef HK3DS_POOL_ENEMY_C_GLOBS
#define HK3DS_POOL_ENEMY_C_GLOBS 4
#endif
#ifndef HK3DS_POOL_COMBAT_OBJECTS
#define HK3DS_POOL_COMBAT_OBJECTS 64
#endif
#ifndef HK3DS_POOL_STALACTITES
#define HK3DS_POOL_STALACTITES 8
#endif
#ifndef HK3DS_POOL_SESSION_CRAWLERS
#define HK3DS_POOL_SESSION_CRAWLERS 8
#endif
#ifndef HK3DS_POOL_SHADE_PARTICLES
#define HK3DS_POOL_SHADE_PARTICLES 128
#endif
#ifndef HK3DS_POOL_UUMUU_BLOOD
#define HK3DS_POOL_UUMUU_BLOOD 64
#endif
#ifndef HK3DS_POOL_FURY_PARTICLES
#define HK3DS_POOL_FURY_PARTICLES 96
#endif
#ifndef HK3DS_POOL_COCOON_PARTICLES
#define HK3DS_POOL_COCOON_PARTICLES 16
#endif
#ifndef HK3DS_POOL_EVENT_PARTICLES
#define HK3DS_POOL_EVENT_PARTICLES 32
#endif
#ifndef HK3DS_POOL_DUST_EMISSIONS
#define HK3DS_POOL_DUST_EMISSIONS 31
#endif
#ifndef HK3DS_POOL_GEO_DUST_EMISSIONS
#define HK3DS_POOL_GEO_DUST_EMISSIONS 16
#endif
#ifndef HK3DS_POOL_DECOR_PARTICLES
#define HK3DS_POOL_DECOR_PARTICLES 512
#endif
#ifndef HK3DS_POOL_FOCUS_PARTICLES
#define HK3DS_POOL_FOCUS_PARTICLES 32
#endif
#endif
#ifndef HK3DS_POOL_AMBIENT_PARTICLES
#define HK3DS_POOL_AMBIENT_PARTICLES 512
#endif
#ifndef HK3DS_POOL_HERO_EFFECT_PARTICLES
#define HK3DS_POOL_HERO_EFFECT_PARTICLES 512
#endif
#ifndef HK3DS_POOL_ROOM_AMBIENT_PARTICLES
#define HK3DS_POOL_ROOM_AMBIENT_PARTICLES 500
#endif
#ifndef HK3DS_POOL_HERO_DEATH_PARTICLES
#define HK3DS_POOL_HERO_DEATH_PARTICLES 640
#endif
#ifndef HK3DS_POOL_GEO_COINS
#define HK3DS_POOL_GEO_COINS 256
#endif
#ifndef HK3DS_POOL_GEO_CHIPS
#define HK3DS_POOL_GEO_CHIPS 192
#endif
#ifndef HK3DS_POOL_SCENE_ENEMIES
#define HK3DS_POOL_SCENE_ENEMIES 64
#endif
#ifndef HK3DS_POOL_SCENE_ENEMIES_A
#define HK3DS_POOL_SCENE_ENEMIES_A 32
#endif
#ifndef HK3DS_POOL_SCENE_ENEMIES_B
#define HK3DS_POOL_SCENE_ENEMIES_B 24
#endif
#ifndef HK3DS_POOL_SCENE_CRAWLERS
#define HK3DS_POOL_SCENE_CRAWLERS 16
#endif
#ifndef HK3DS_POOL_SCENE_SPITTERS
#define HK3DS_POOL_SCENE_SPITTERS 12
#endif
#ifndef HK3DS_POOL_ENEMY_C
#define HK3DS_POOL_ENEMY_C 24
#endif
#ifndef HK3DS_POOL_ENEMY_C_SHOTS
#define HK3DS_POOL_ENEMY_C_SHOTS 40
#endif
#ifndef HK3DS_POOL_ENEMY_C_GLOBS
#define HK3DS_POOL_ENEMY_C_GLOBS 12
#endif
#ifndef HK3DS_POOL_COMBAT_OBJECTS
#define HK3DS_POOL_COMBAT_OBJECTS 128
#endif
#ifndef HK3DS_POOL_STALACTITES
#define HK3DS_POOL_STALACTITES 32
#endif
#ifndef HK3DS_POOL_SESSION_CRAWLERS
#define HK3DS_POOL_SESSION_CRAWLERS 16
#endif
#ifndef HK3DS_POOL_SHADE_PARTICLES
#define HK3DS_POOL_SHADE_PARTICLES 512
#endif
#ifndef HK3DS_POOL_UUMUU_BLOOD
#define HK3DS_POOL_UUMUU_BLOOD 512
#endif
#ifndef HK3DS_POOL_FURY_PARTICLES
#define HK3DS_POOL_FURY_PARTICLES 384
#endif
#ifndef HK3DS_POOL_COCOON_PARTICLES
#define HK3DS_POOL_COCOON_PARTICLES 60
#endif
#ifndef HK3DS_POOL_EVENT_PARTICLES
#define HK3DS_POOL_EVENT_PARTICLES 128
#endif
#ifndef HK3DS_POOL_DUST_EMISSIONS
#define HK3DS_POOL_DUST_EMISSIONS 127
#endif
#ifndef HK3DS_POOL_GEO_DUST_EMISSIONS
#define HK3DS_POOL_GEO_DUST_EMISSIONS 64
#endif
#ifndef HK3DS_POOL_DECOR_PARTICLES
#define HK3DS_POOL_DECOR_PARTICLES 7808
#endif
#ifndef HK3DS_POOL_FOCUS_PARTICLES
#define HK3DS_POOL_FOCUS_PARTICLES 128
#endif
namespace hk3ds::pools {
inline constexpr unsigned ambientParticles=HK3DS_POOL_AMBIENT_PARTICLES;
inline constexpr unsigned heroEffectParticles=HK3DS_POOL_HERO_EFFECT_PARTICLES;
inline constexpr unsigned roomAmbientParticles=HK3DS_POOL_ROOM_AMBIENT_PARTICLES;
inline constexpr unsigned heroDeathParticles=HK3DS_POOL_HERO_DEATH_PARTICLES;
inline constexpr unsigned geoCoins=HK3DS_POOL_GEO_COINS;
inline constexpr unsigned geoChips=HK3DS_POOL_GEO_CHIPS;
inline constexpr unsigned sceneEnemies=HK3DS_POOL_SCENE_ENEMIES;
inline constexpr unsigned sceneEnemiesA=HK3DS_POOL_SCENE_ENEMIES_A;
inline constexpr unsigned sceneEnemiesB=HK3DS_POOL_SCENE_ENEMIES_B;
inline constexpr unsigned sceneCrawlers=HK3DS_POOL_SCENE_CRAWLERS;
inline constexpr unsigned sceneSpitters=HK3DS_POOL_SCENE_SPITTERS;
inline constexpr unsigned enemyC=HK3DS_POOL_ENEMY_C;
inline constexpr unsigned enemyCShots=HK3DS_POOL_ENEMY_C_SHOTS;
inline constexpr unsigned enemyCGlobs=HK3DS_POOL_ENEMY_C_GLOBS;
inline constexpr unsigned combatObjects=HK3DS_POOL_COMBAT_OBJECTS;
inline constexpr unsigned stalactites=HK3DS_POOL_STALACTITES;
inline constexpr unsigned sessionCrawlers=HK3DS_POOL_SESSION_CRAWLERS;
inline constexpr unsigned shadeParticles=HK3DS_POOL_SHADE_PARTICLES;
inline constexpr unsigned uumuuBlood=HK3DS_POOL_UUMUU_BLOOD;
inline constexpr unsigned furyParticles=HK3DS_POOL_FURY_PARTICLES;
inline constexpr unsigned cocoonParticles=HK3DS_POOL_COCOON_PARTICLES;
inline constexpr unsigned eventParticles=HK3DS_POOL_EVENT_PARTICLES;
inline constexpr unsigned dustEmissions=HK3DS_POOL_DUST_EMISSIONS;
inline constexpr unsigned geoDustEmissions=HK3DS_POOL_GEO_DUST_EMISSIONS;
inline constexpr unsigned decorParticles=HK3DS_POOL_DECOR_PARTICLES;
inline constexpr unsigned focusParticles=HK3DS_POOL_FOCUS_PARTICLES;
}
