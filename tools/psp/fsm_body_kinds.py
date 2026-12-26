"""Enemies with no native code that the game runs on the shared FSM body (src/scene_enemies.cpp FsmBody).


The same kinds, in the same order, as include/fsm_body_kinds.hpp. One row per kind:
  stem     <stem>-anim.bin, the kind's bank (tools/psp/transcode_anim_libraries.py --bank <stem>-anim.bin)
  prefabs  scene.bin prefab names (tools/psp/room_stage.py stages the bank for rooms that place one)
  fsms     its FSMs the game runs (tools/psp/fsm_enemies.py keeps them in the room table)
  asset, object  its original tk2d animation library; clips: names the library must have
Adding a kind: a SceneEnemyKind before GruzMother, a row in the header, a row here.
"""

_KIND_STEMS = (
    "jellyfish", "ceiling-dropper", "moss-flyer", "zombie-miner", "spider-mini", "crystal-flyer",
    "baby-centipede", "slash-spider", "bee-stinger", "bee-hatchling", "flukeman", "fluke-fly",
    "inflater", "heavy-flyer", "lazy-flyer", "mines-crawler", "lazer-bug", "mushroom-turret",
    "mushroom-baby", "mushroom-roller", "mantis-flyer", "mage", "mage-blob", "plant-trap",
    "royal-zombie-coward", "great-shield-zombie", "garden-zombie", "grave-zombie", "bursting-zombie",
    "flip-hopper", "zombie-fungus", "mossman-runner", "acid-flyer", "fat-fly", "plant-turret",
    "mantis-heavy", "crystal-crawler", "beam-miner", "royal-zombie", "royal-zombie-fat", "mage-balloon",
    "mage-knight", "spitting-zombie", "bursting-bouncer", "zombie-shield", "angry-buzzer", "hopper",
    "giant-hopper", "super-spitter", "blow-fly", "centipede-hatcher", "zombie-hive", "big-bee",
    "mega-fat-bee", "lesser-mawlek", "mawlek-turret", "false-knight", "hatcher-baby", "aspid-mother",
    "gorb", "galien", "elder-hu", "markoth", "marmu", "no-eyes", "xero", "massive-moss-charger",
    "flukemarm", "gruz-mother", "brooding-mawlek", "leaping", "zombie-guard", "brawler", "baldur",
    "nosk", "hive-knight", "god-tamer", "grey-prince-zote", "hollow-knight", "broken-vessel",
    "soul-master", "crystal-guardian", "enraged-guardian", "traitor-lord", "collector", "hornet-2",
    "vengefly-king", "grimm", "moss-knight-fat", "parasite-balloon", "dung-defender", "mantis-lords",
    "watcher-knights", "uumuu-body", "nightmare-grimm", "radiance",
    "royal-zombie-guard", "white-palace-fly", "white-palace-servant",
    "nailmasters", "paintmaster-sheo", "great-nailsage-sly", "winged-nosk",
    "zote-boss", "zote-crew", "zoteling", "pale-lurker", "fat-fluke",
    "colosseum-shield", "colosseum-miner", "colosseum-roller", "colosseum-worm", "colosseum-sentry", "colosseum-mosquito",
    "colosseum-buzzer", "colosseum-blobble", "colosseum-hopper", "colosseum-mawlek",
)
_KIND_MODULES = {path.stem: __import__("runpy").run_path(str(path))["KIND"]
                 for path in __import__("pathlib").Path(__file__).with_name("fsm_kinds").glob("*.py")}
if set(_KIND_MODULES) != set(_KIND_STEMS):
    raise RuntimeError("FSM kind module stems do not match the stable registry order")
KINDS = tuple(_KIND_MODULES[stem] for stem in _KIND_STEMS)

def prefab_matches(name, base):
    """Match a prefab name as scene_enemies.cpp::prefab does."""
    if not name.startswith(base):
        return False
    suffix = name[len(base):]
    if not suffix:
        return True
    if not suffix.startswith(' '):
        return False
    suffix = suffix[1:]
    if suffix.startswith('('):
        suffix = suffix[1:]
        if not suffix.endswith(')'):
            return False
        suffix = suffix[:-1]
    return suffix.isdigit()


def kinds_for_prefab(name):
    """Every FSM-body kind a runtime prefab name can select: some prefabs belong to more than one kind (Mega Fat Bee)."""
    return tuple(kind for kind in KINDS if any(base and prefab_matches(name, base) for base in kind['prefabs']))

BOSS_KIND_STEMS = frozenset((
    'false-knight', 'gorb', 'galien', 'elder-hu', 'markoth', 'marmu', 'no-eyes', 'xero',
    'massive-moss-charger', 'flukemarm', 'gruz-mother', 'brooding-mawlek', 'nosk', 'hive-knight', 'mega-fat-bee',
    'god-tamer', 'grey-prince-zote', 'hollow-knight', 'broken-vessel', 'soul-master',
    'crystal-guardian', 'enraged-guardian', 'traitor-lord', 'collector', 'hornet-2', 'vengefly-king',
    'grimm', 'dung-defender', 'mantis-lords', 'watcher-knights', 'uumuu-body', 'nightmare-grimm',
    'radiance', 'nailmasters', 'paintmaster-sheo', 'great-nailsage-sly', 'winged-nosk',
    'zote-boss', 'zote-crew', 'zoteling', 'pale-lurker',
))
BOSS_PREFABS = frozenset(prefab for stem in BOSS_KIND_STEMS
                         for prefab in _KIND_MODULES[stem]['prefabs'] if prefab) | {
    'HK Prime', 'Absolute Radiance', 'Mega Jellyfish GG', 'Mega Zombie Beam Miner (1)',
    'Zombie Beam Miner Rematch', 'Mage Lord Phase2', 'Dream Mage Lord Phase2',
}

# tk2d libraries of pooled prefabs that are not an enemy kind's (tools/psp/room_prefab_pool.py visual rows): one bank
# each, converted like a kind's (transcode_anim_libraries.py --bank <stem>-anim.bin) and staged for rooms whose
# room-spawns.bin names it. Same order as fsmEffectBanks in include/fsm_body_kinds.hpp.
# A pooled prefab whose library is in neither table gets no visual row (room_prefab_pool reports it).
# sprites: Unity Sprites (asset file, path id) of SpriteRenderer prefabs, one single-frame clip each named by the sprite.
# libraries: further tk2d libraries (asset file, path id, clip names) of which only the named clips go into the bank
# (the shared effects library resources.assets 21298 holds dozens of clips; a room uses one or two).
# One bank per room's effects where they share a room: every bank costs at least one PSP texture page (~257 KB).
EFFECT_BANKS = (
    dict(stem='enemy-hit-effects', asset=None, object=0, clips=(), sprites=(('resources.assets', 3613),),
         libraries=(('resources.assets', 21298, ('Slash Ghost 1', 'Slash Ghost 2', 'Slash Shade')),)),
    # False Knight (Crossroads_10): Shockwave Spurt / Spurt L (sharedassets48 68 / 67, library sharedassets32 path 745),
    # the Falling Barrel's SpriteRenderer sprite barrel_fall0000 (sharedassets48 61, sprite 51), Slam Effect R
    # (resources 5386: clip Slam of the effects library resources 21298) and Death Wave Infected R (resources 4676:
    # sprite item_get_ball_o0001, resources 2860), the rubble rocks.
    dict(stem='false-knight-effects', asset='sharedassets32.assets', object=745,
         clips=('Idle', 'Impact', 'Shockwave', 'Shockwave Spurt'),
         # Stun Effect (resources 4091, FalseyControl Stun Start): SpriteRenderer stun_impact_effect0000 (resources 2248).
         sprites=(('sharedassets48.assets', 51), ('resources.assets', 2860), ('resources.assets', 2248)),
         sprite_controllers=(('resources.assets', 2248, 1389),),
         libraries=(('resources.assets', 21298, ('Slam',)),),
         # DebrisParticle rocks (Particle Rock Small / Large, resources 4328 / 7254, FK Floor rubble): their
         # randomSpriteIds, sprites of the tk2d collection Debris (resources 22286), each a single-frame clip named
         # after the sprite. On this bank's page: a PSP page is 512x512 whatever it holds.
         collection_sprites=(('resources.assets', 22286, ('rock_01', 'rock_02', 'rock_03', 'rock_04', 'rock_01_b',
                                                          'rock_02_b', 'rock_03_b', 'rock_04_b')),)),
    dict(stem='hollow-knight-plume', asset=None, object=0, clips=(), sprites=(),
         libraries=(('sharedassets409.assets', 106, ('Plume Antic', 'Plume Burst')),)),
    dict(stem='soul-orb', asset=None, object=0, clips=(), sprites=(('resources.assets', 2760),)),
    dict(stem='grimmchild-1', knight=True, asset=None, object=0, clips=(), sprites=(), libraries=(('resources.assets', 25178, ('Idle 1', 'Fly 1', 'Tele Out 1', 'Tele In 1', 'TurnToIdle 1', 'Sleep 1', 'Wake 1')),)),
    dict(stem='grimmchild-2', knight=True, asset=None, object=0, clips=(), sprites=(), libraries=(('resources.assets', 25178, ('Idle 2', 'Fly 2', 'Antic 2', 'Shoot 2', 'Tele Out 2', 'Tele In 2', 'TurnToIdle 2', 'Sleep 2', 'Wake 2', 'Flameball', 'Flameball Impact', 'Burst')),)),
    dict(stem='grimmchild-3', knight=True, asset=None, object=0, clips=(), sprites=(), libraries=(('resources.assets', 25178, ('Idle 3', 'Fly 3', 'Antic 3', 'Shoot 3', 'Tele Out 3', 'Tele In 3', 'TurnToIdle 3', 'Sleep 3', 'Wake 3', 'Flameball', 'Flameball Impact', 'Burst')),)),
    dict(stem='grimmchild-4', knight=True, asset=None, object=0, clips=(), sprites=(), libraries=(('resources.assets', 25178, ('Idle 4', 'Fly 4', 'Antic 4', 'Shoot 4', 'Tele Out 4', 'Tele In 4', 'TurnToIdle 4', 'Sleep 4', 'Wake 4', 'Flameball', 'Flameball Impact', 'Burst')),)),
)


def bank_stem(asset, obj, clip=None):
    """Bank stem of a tk2d library (asset file, path id): an enemy kind's or an effect bank's, else None."""
    for k in KINDS + EFFECT_BANKS:
        if k['asset'] and k['asset'] == asset and k['object'] == obj:
            return k['stem']
        if any(a == asset and o == obj and (clip is None or clip in clips) for a, o, clips in k.get('libraries', ())):
            return k['stem']
    return None


def bank_has_clip(stem, asset, obj, clip):
    """True when the bank holds this clip of the library: all of its own library's clips, only the named ones of a
    further library (libraries)."""
    for k in KINDS + EFFECT_BANKS:
        if k['stem'] != stem:
            continue
        if k['asset'] == asset and k['object'] == obj:
            return True
        return any(a == asset and o == obj and clip in c for a, o, c in k.get('libraries', ()))
    return False


def collection_bank(asset, collection, name):
    """Bank stem holding a tk2d collection sprite (asset file, collection path id, sprite name), else None."""
    for k in EFFECT_BANKS:
        if any(a == asset and c == collection and name in n for a, c, n in k.get('collection_sprites', ())):
            return k['stem']
    return None


def sprite_bank(asset, obj):
    """Bank stem holding a Unity Sprite (asset file, path id) as a single-frame clip, else None."""
    for k in EFFECT_BANKS:
        if (asset, obj) in k.get('sprites', ()):
            return k['stem']
    return None
