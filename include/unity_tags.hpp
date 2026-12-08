#pragma once
// GameObject.m_Tag names: Unity built-ins and, from 20000, the original TagManager list (globalgamemanagers,
// read with tools/psp/export_room_components.py notes). GetTag / GameObjectCompareTag name the tag from these.
namespace hk3ds {
inline const char* unityTagName(unsigned id) {
    switch (id) {
    case 0: return "Untagged"; case 1: return "Respawn"; case 2: return "Finish";
    case 3: return "EditorOnly"; case 5: return "MainCamera"; case 6: return "Player";
    case 7: return "GameController";
    default: break;
    }
    static const char* const custom[] = {
        "TileMap", "GameManager", "BlackOverlay", "HeroBox", "Nail Attack", "RespawnPoint", "HeroWalkable",
        "SceneManager", "HeroLight", "Battle Gate", "Battle Scene", "CameraParent", "Terrain", "Canvas", "UIManager",
        "Hero Spell", "Enemy Message", "Orb Target", "Vignette", "RespawnTrigger", "Boss Corpse", "Heart Piece",
        "TransitionGate", "UI Soul Orb", "Shade Marker", "Hud Camera", "Cinematic", "Roar", "Stag Grate", "Platform",
        "Boss", "GeoCounter", "CameraTarget", "StagMapMarker", "HeroFootsteps", "Save Icon", "HeroLightMain",
        "Beta End", "Shop Window", "Journal Up Msg", "Charms Pane", "Inventory Top", "Charm Get Msg", "Acid",
        "Soul Vessels", "Teleplane", "Water Surface", "Relic Get Msg", "Fireball Safe", "Baby Centipede",
        "Knight Hatchling", "Dream Attack", "Infected Flag", "Ghost Warrior NPC", "Extra Tag", "Dream Plant",
        "Dream Orb", "Geo", "Sharp Shadow", "Boss Attack", "Nail Beam", "Grub Bottle", "Colosseum Manager",
        "Wall Breaker", "Ignore Hatchling", "Hatchling Magnet", "Spell Vulnerable", "Hopper", "Set Extrapolate",
        "Orbit Shield", "Grimmchild", "WindyGrass", "Weaverling",
    };
    return id >= 20000 && id - 20000 < sizeof custom / sizeof *custom ? custom[id - 20000] : nullptr;
}
}
