"""Enemies with no native code that the game runs on the shared FSM body (src/scene_enemies.cpp FsmBody).

The same kinds, in the same order, as include/fsm_body_kinds.hpp. One row per kind:
  stem     <stem>-anim.bin, the kind's bank (tools/psp/transcode_anim_libraries.py --bank <stem>-anim.bin)
  prefabs  scene.bin prefab names (tools/psp/room_stage.py stages the bank for rooms that place one)
  fsms     its FSMs the game runs (tools/psp/fsm_enemies.py keeps them in the room table)
  asset, object  its original tk2d animation library; clips: names the library must have
Adding a kind: a SceneEnemyKind before GruzMother, a row in the header, a row here.
"""

KINDS = (
    dict(stem='ceiling-dropper', prefabs=('Ceiling Dropper',), fsms=('Ceiling Dropper',),
         asset='sharedassets33.assets', object=908, clips=('Idle', 'Idle To Dive', 'Dive')),
    dict(stem='moss-flyer', prefabs=('Moss Flyer',), fsms=('Moss Flyer',),
         asset='sharedassets200.assets', object=16, clips=('Rest', 'Shake', 'Appear', 'Fly', 'TurnToFly')),
    dict(stem='zombie-miner', prefabs=('Zombie Miner', 'Zombie Miner 1'), fsms=('Zombie Miner',),
         asset='sharedassets73.assets', object=179, clips=('Idle', 'Run', 'Turn', 'Attack', 'Evade', 'Mining', 'Startle')),
    dict(stem='spider-mini', prefabs=('Spider Mini',), fsms=('Spider', 'Shoot'),
         asset='sharedassets279.assets', object=47, clips=('Run', 'Turn', 'Retreat', 'Spit Antic', 'Spit Fire')),
    dict(stem='crystal-flyer', prefabs=('Crystal Flyer',), fsms=('Crystal Flyer',),
         asset='sharedassets251.assets', object=78, clips=('Fly', 'Attack', 'Turn To Fly')),
    dict(stem='baby-centipede', prefabs=('Baby Centipede',),
         fsms=('Centipede', 'Dig Decision', 'Attack Decision', 'Dig Away'),
         asset='sharedassets278.assets', object=85,
         clips=('Appear', 'Walk', 'TurnToWalk', 'WalkToWall', 'Wall Climb', 'Climb Over', 'Leap Antic', 'Leap', 'Land',
                'Dig', 'Death', 'Death Air', 'Death Land')),
    dict(stem='slash-spider', prefabs=('Slash Spider',), fsms=('Slash Spider', 'Set Invincible'),
         asset='sharedassets292.assets', object=52,
         clips=('Attack Antic 1', 'Block', 'Death Mask 01', 'Death Mask 02', 'Death Land', 'Idle', 'Rest to Run', 'Retreat', 'Run', 'Snap', 'Death Air', 'Rest', 'Turn', 'Attack Antic 2', 'Attack Recover 1', 'Attack 1', 'Attack 2', 'Attack 3', 'Attack 4', 'Attack 5', 'Attack Recover 2', 'Attack Antic Quick')),
    dict(stem='bee-stinger', prefabs=('Bee Stinger',), fsms=('Bee Stinger',),
         asset='sharedassets384.assets', object=170,
         clips=('Death Land', 'Fly', 'Attack Antic', 'Spawn', 'TurnToFly', 'Attack End', 'Death Air', 'Attack', 'Drill Effect')),
    dict(stem='bee-hatchling', prefabs=('Bee Hatchling Ambient',), fsms=('Bee',),
         asset='sharedassets138.assets', object=135,
         clips=('Birth', 'Death Air', 'Idle', 'Jump', 'Run', 'TurnToRun', 'Turn', 'Bee Fly', 'Bee TurnToFly', 'Bee Death Air', 'Land', 'Jump Antic')),
    dict(stem='flukeman', prefabs=('Flukeman',), fsms=('Flukeman', 'Drowner'),
         asset='sharedassets350.assets', object=92,
         clips=('Top Cry', 'Idle', 'Run', 'Startle', 'Bot Climb', 'Walk', 'Bot Air', 'Bot Land', 'Bot Revive', 'Bot Run', 'Bot Turn', 'Bot TurnToRun', 'Top Fall', 'Top Fly', 'Drown', 'Turn')),
    dict(stem='fluke-fly', prefabs=('Fluke Fly',), fsms=('Fluke Fly', 'Hit Launch'),
         asset='sharedassets350.assets', object=93,
         clips=('Attack', 'Idle', 'Startle', 'Turn', 'To Idle')),
    dict(stem='inflater', prefabs=('Inflater',), fsms=('Inflater',),
         asset='sharedassets349.assets', object=155,
         clips=('Death', 'Inflate', 'Inflate Bounce', 'Inflate Idle', 'Inflate TurnToIdle', 'Small Idle', 'Small TurnToIdle', 'Deflate')),
    dict(stem='heavy-flyer', prefabs=('Mantis Heavy Flyer',), fsms=('Heavy Flyer',),
         asset='sharedassets34.assets', object=936,
         clips=('Fly', 'Shot End', 'Shoot Antic', 'TurnToFly', 'Shot', 'Shoot')),
    dict(stem='lazy-flyer', prefabs=('Lazy Flyer',), fsms=('Lazy Flyer',),
         asset='sharedassets154.assets', object=12,
         clips=('Fly', 'Glide', 'Turn')),
    dict(stem='mines-crawler', prefabs=('Mines Crawler',), fsms=('Mines Crawler', 'Hit Crystals'),
         asset='sharedassets256.assets', object=50, clips=('Walk', 'Turn', 'Attack Antic')),
    dict(stem='lazer-bug', prefabs=('Crystallised Lazer Bug',), fsms=('Laser Bug',),
         asset='sharedassets252.assets', object=56, clips=('Shoot', 'Turn', 'Walk')),
    dict(stem='mushroom-turret', prefabs=('Mushroom Turret',), fsms=('Shroom Turret',),
         asset='sharedassets167.assets', object=154, clips=('Attack', 'Explode', 'Idle 1')),
    dict(stem='mushroom-baby', prefabs=('Mushroom Baby',), fsms=('Shroom Mini',),
         asset='sharedassets169.assets', object=210, clips=('Attack', 'Idle', 'Mini Turn')),
    dict(stem='mushroom-roller', prefabs=('Mushroom Roller',), fsms=('Mush Roller',),
         asset='sharedassets169.assets', object=210, clips=('Attack', 'Idle', 'Mini Turn')),
    dict(stem='mantis-flyer', prefabs=('Mantis Flyer Child',), fsms=('Mantis Flyer',),
         asset='sharedassets176.assets', object=203, clips=('Attack', 'Fly', 'Rest')),
    dict(stem='mage', prefabs=('Mage',), fsms=('Mage',),
         asset='sharedassets34.assets', object=881, clips=('Cast', 'Idle', 'Turn To Idle')),
    dict(stem='mage-blob', prefabs=('Mage Blob 1', 'Mage Blob 2'), fsms=('Blob',),
         asset='sharedassets34.assets', object=1109, clips=('Charge1', 'Charge2', 'Walk1')),
    dict(stem='plant-trap', prefabs=('Plant Trap',), fsms=('Plant Trap Control',),
         asset='sharedassets128.assets', object=202, clips=('Idle', 'Retract', 'Snap Ready')),
    dict(stem='royal-zombie-coward', prefabs=('Royal Zombie Coward',), fsms=('Coward Swipe',),
         asset='sharedassets84.assets', object=132, clips=('Attack Cooldown', 'Idle', 'Turn')),
    dict(stem='great-shield-zombie', prefabs=('Great Shield Zombie',), fsms=('ZombieShieldControl',),
         asset='sharedassets83.assets', object=69, clips=('Attack1 Antic', 'Attack1 Slash', 'Idle')),
    dict(stem='garden-zombie', prefabs=('Garden Zombie',), fsms=('Attack',),
         asset='sharedassets203.assets', object=98, clips=('Attack Start', 'Attack', 'Idle')),
    dict(stem='grave-zombie', prefabs=('Grave Zombie',), fsms=('Attack',),
         asset='sharedassets245.assets', object=60, clips=('Attack Anticipate', 'Attack Lunge', 'Attack Cooldown')),
    dict(stem='bursting-zombie', prefabs=('Bursting Zombie',), fsms=('Attack',),
         asset='sharedassets33.assets', object=935, clips=('Idle', 'Attack Antic', 'Run')),
    dict(stem='flip-hopper', prefabs=('Flip Hopper',), fsms=('Attack',),
         asset='sharedassets349.assets', object=158, clips=('Flip', 'Side A Turn', 'Side B Hop')),
    dict(stem='zombie-fungus', prefabs=('Zombie Fungus A', 'Zombie Fungus B'), fsms=('Fungus Zombie Attack',),
         asset='sharedassets138.assets', object=160, clips=('Attack', 'Idle', 'Walk')),
    dict(stem='mossman-runner', prefabs=('Mossman_Runner',), fsms=('Zombie Swipe',),
         asset='sharedassets128.assets', object=192, clips=('Attack Anticipate', 'Idle', 'Walk')),
    dict(stem='acid-flyer', prefabs=('Acid Flyer',), fsms=('Acid Flyer', 'Tween'),
         asset='sharedassets138.assets', object=149, clips=('Fly', 'TurnToFly', 'Bounce')),
    dict(stem='fat-fly', prefabs=('Fat Fly',), fsms=('Fatty Fly Attack', 'fat fly bounce'),
         asset='sharedassets147.assets', object=98, clips=('Fly', 'Attack')),
    dict(stem='plant-turret', prefabs=('Plant Turret', 'Plant Turret Right'), fsms=('Plant Turret',),
         asset='sharedassets140.assets', object=132, clips=('Idle', 'Cover', 'Shoot')),
    dict(stem='mantis-heavy', prefabs=('Mantis Heavy',), fsms=('Mantis',),
         asset='sharedassets34.assets', object=1059, clips=('Attack Antic', 'Jump Antic', 'Idle')),
    dict(stem='crystal-crawler', prefabs=('Crystal Crawler',), fsms=('Crawler', 'Hit Crystals'),
         asset='sharedassets249.assets', object=88, clips=('Head Bounce', 'Turn', 'Walk')),
    dict(stem='beam-miner', prefabs=('Zombie Beam Miner',), fsms=('Beam Miner',),
         asset='sharedassets73.assets', object=165, clips=('Evade', 'Idle', 'Run')),
    dict(stem='royal-zombie', prefabs=('Royal Zombie 1',), fsms=('Attack',),
         asset='sharedassets84.assets', object=126, clips=('Attack', 'Idle', 'Turn')),
    dict(stem='royal-zombie-fat', prefabs=('Royal Zombie Fat',), fsms=('Attack',),
         asset='sharedassets84.assets', object=133, clips=('Attack', 'Idle', 'Turn')),
    dict(stem='mage-balloon', prefabs=('Mage Balloon',), fsms=('Control',),
         asset='sharedassets34.assets', object=977, clips=('Spawn', 'Idle', 'TurnToIdle')),
    dict(stem='mage-knight', prefabs=('Mage Knight',), fsms=('Mage Knight',),
         asset='sharedassets34.assets', object=1104, clips=('Cast', 'Idle', 'Run')),
    dict(stem='spitting-zombie', prefabs=('Spitting Zombie',), fsms=('Spit',),
         asset='sharedassets33.assets', object=803, clips=('Attack', 'Idle', 'Jump Attack')),
    dict(stem='bursting-bouncer', prefabs=('Bursting Bouncer',), fsms=('Bouncer Control', 'Drip'),
         asset='sharedassets32.assets', object=836, clips=('Fly', 'Turn')),
    dict(stem='zombie-shield', prefabs=('Zombie Shield',), fsms=('ZombieShieldControl',),
         asset='sharedassets54.assets', object=68, clips=('Attack1 A', 'Attack 3', 'Idle')),
    dict(stem='angry-buzzer', prefabs=('Angry Buzzer',), fsms=('Control',),
         asset='sharedassets34.assets', object=926, clips=('Chase', 'Idle', 'Startle')),
    dict(stem='hopper', prefabs=('Hopper',), fsms=('Hopper',),
         asset='sharedassets33.assets', object=856,
         clips=('Idle', 'Jump', 'Death')),
    dict(stem='giant-hopper', prefabs=('Giant Hopper',), fsms=('Hopper',),
         asset='sharedassets33.assets', object=834,
         clips=('Jump', 'Idle', 'Flap', 'Death')),
    dict(stem='super-spitter', prefabs=('Super Spitter',), fsms=('spitter',),
         asset='sharedassets32.assets', object=733,
         clips=('Idle', 'Attack Antic', 'Attack', 'Death Air', 'TurnToFly')),
    dict(stem='blow-fly', prefabs=('Blow Fly',), fsms=('Blow Fly',),
         asset='sharedassets306.assets', object=70,
         clips=('BounceToFly', 'Death Air', 'Fly', 'TurnToFly', 'Death Land')),
    dict(stem='centipede-hatcher', prefabs=('Centipede Hatcher',), fsms=('Centipede Hatcher',),
         asset='sharedassets286.assets', object=73,
         clips=('Birth Antic', 'Birth', 'Angry', 'TurnToAngry', 'Idle', 'TurnToIdle')),
    dict(stem='zombie-hive', prefabs=('Zombie Hive',), fsms=('Hive Zombie',),
         asset='sharedassets138.assets', object=135,
         clips=('Birth', 'Death Air', 'Idle', 'Jump', 'Run', 'TurnToRun', 'Turn', 'Bee Fly', 'Bee TurnToFly', 'Bee Death Air', 'Land', 'Jump Antic')),
    dict(stem='big-bee', prefabs=('Big Bee',), fsms=('Big Bee',),
         asset='sharedassets386.assets', object=32,
         clips=('Bounce', 'Attack', 'Death Air', 'Fly', 'TurnToFly', 'Attack Start', 'Attack Loop', 'Death Land')),
    dict(stem='lesser-mawlek', prefabs=('Lesser Mawlek',), fsms=('Lesser Mawlek',),
         asset='sharedassets34.assets', object=1127,
         clips=('Rest', 'Rest To Run', 'Run Forward', 'Shoot', 'Slash', 'TurnToRun', 'Slash Recover 1', 'Run Back', 'Shoot Antic', 'Slash Antic', 'Slash Recover 2')),
    dict(stem='mawlek-turret', prefabs=('Mawlek Turret', 'Mawlek Turret Ceiling'), fsms=('Mawlek Turret',),
         asset='sharedassets344.assets', object=120,
         clips=('Death', 'Death Stun', 'Death Chunk 01', 'Death Chunk 02', 'Sleep', 'Death Chunk 03', 'Death Chunk 04', 'Active', 'Death Instant')),
    # False Knight (Crossroads_10, level48): FalseyControl and Check Health on the body; Head, Death Head and Hitter use
    # the same library (sharedassets47 path 9). The library holds three unnamed clips no FSM plays.
    dict(stem='false-knight', prefabs=('False Knight New',), fsms=('FalseyControl', 'Check Health'),
         asset='sharedassets47.assets', object=9, skip_unnamed=True,
         clips=('Idle', 'Jump Antic', 'Land', 'Jump', 'Attack Antic', 'Turn', 'Jump Attack Up', 'Jump Attack Hit 1',
                'Jump Attack Hit 2', 'Jump Attack Hit 3', 'Attack', 'Attack Recover', 'Blank', 'Run Antic', 'Run',
                'Stun Roll', 'Stun Roll End', 'Stun Open', 'Stun Hit', 'Stun Recover', 'Rage', 'Death Fall',
                'Head Idle', 'Death Land', 'Head Hit', 'Death Head 1', 'Death Head 2', 'Death Spaz', 'Body',
                'Mace Emerge', 'Mace Leave', 'Stun Opened', 'Head Spaz', 'Mace Roll')),
    dict(stem='leaping', prefabs=('Zombie Leaper',), fsms=('Zombie Leap',),
         asset='sharedassets57.assets', object=82,
         clips=('Idle', 'Walk', 'Turn', 'Attack', 'Land', 'Death Air', 'Death Land')),
    dict(stem='zombie-guard', prefabs=('Zombie Guard',), fsms=('Zombie Guard',),
         asset='sharedassets58.assets', object=57,
         clips=('Dormant', 'Wake', 'Walk', 'Run', 'Start Move', 'Idle', 'Stop Run', 'Stop Walk', 'Turn',
                'Attack', 'Anticipate', 'Startle', 'Death Air', 'Death Land', 'Stomp Antic', 'Stomp Land',
                'Hit', 'Attack2', 'Swipe', 'Stomp Jump', 'Death Stun', 'Shockwave Spurt')),
)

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
