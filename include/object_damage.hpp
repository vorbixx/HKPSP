#pragma once
// DamageHero.damageDealt (hazard type 1) of the original levels' objects that stand outside every enemy body: hammers,
// rings, laser beams, spike platforms. "Parent/Name" where the name alone is not unique; copies "Name (3)" / "Name 12"
// share the entry of "Name"; "Scene:" in front where one room differs, before the general entry. Enemies and their child colliders are in contact_damage.hpp.
namespace hk3ds {
inline constexpr const char* objectDamageTable =
    "Laser Turret/Beam=1\n"
    "Laser Turret Frames/Beam=1\n"
    "GG_Crystal_Guardian_2:Laser Turret Mega/Beam=2\n"
    "Mines_32:Laser Turret Mega/Beam=2\n"
    "Laser Turret Mega/Beam=1\n"
    "Laser Turret q/Beam=1\n"
    "Bee Dropper=1\n"
    "Box Big=1\n"
    "Box Impact=1\n"
    "Box Small=1\n"
    "Box Up=1\n"
    "Lurker Barb/Damager=1\n"
    "Dung Pillar=1\n"
    "Gas Explosion M=2\n"
    "Grimm Spike=1\n"
    "Galien Hammer/Hit Idle=1\n"
    "Galien Hammer/Hit Spin=1\n"
    "Hive Knight Glob=1\n"
    "Laser Turret Frames=1\n"
    "Nightmare Spike=2\n"
    "No Eyes Head=1\n"
    "Radiant Beam=2\n"
    "Radiant Spike=1\n"
    "Spikes Bottom=1\n"
    "Spikes Top=1\n"
    "Stalactite Hazard=1\n"
    "Stinger=1\n"
    "Zap Cloud=1\n"
    "hero_damager=2\n"
    "slash_core/hurtbox=2\n";
}  // namespace hk3ds
