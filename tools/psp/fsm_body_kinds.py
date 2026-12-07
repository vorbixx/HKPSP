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
)
