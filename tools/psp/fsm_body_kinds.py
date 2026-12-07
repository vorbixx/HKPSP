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
)
