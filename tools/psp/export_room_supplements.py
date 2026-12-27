"""Room supplements the room FSMs need, read from the original assets with UnityPy (no AssetRipper).

Player builds once lacked these: they came from developer-only steps, so the Snail Shaman had no art and
FSM spawns (spits, shots, spawned enemies) did nothing (2026-12-10). The room list is
tools/psp/room_supplements.json.

    python tools/psp/export_room_supplements.py tk2d      # tk2d meshes per owner, before supplement_fsm_animators
    python tools/psp/export_room_supplements.py prefabs   # FSM-spawned prefabs, after the room supplements
"""
import json
import os
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'tools/psp')]
LIST = json.loads((Path(__file__).with_name('room_supplements.json')).read_text(encoding='utf-8'))


def dialogue_owners(fsms, level):
    return {f'{level}-{owner}.json' for owner, _, fsm, _ in fsms
            if any(action['type'] == 'CallMethodProper'
                   and action['params'].get('behaviour') == 'DialogueBox'
                   and action['params'].get('methodName') == 'StartConversation'
                   for state in fsm['states'] for action in state['actions'])}


def npc_shop_owners(fsms, level, mapping):
    """Admit every FSM-owned NPC/shop hierarchy, not only dialogue call sites."""
    dialogue = dialogue_owners(fsms, level)
    animated = {row['go'] for row in mapping.get('mesh_renderer_audit', ())
                if 'tk2dSprite' in row['components'] and 'tk2dSpriteAnimator' in row['components']}
    def mentions_shop(value):
        if isinstance(value, str):
            return 'shop' in value.casefold()
        if isinstance(value, dict):
            return any(mentions_shop(item) for item in value.values())
        if isinstance(value, list):
            return any(mentions_shop(item) for item in value)
        return False
    return dialogue | {f'{level}-{owner}.json' for owner, _, fsm, _ in fsms
                       if f'{level}-{owner}.json' in animated and mentions_shop(fsm)}


def self_animation_clips(fsms, level, mapping):
    animated = {row['go'] for row in mapping.get('mesh_renderer_audit', ())
                if 'tk2dSprite' in row['components'] and 'tk2dSpriteAnimator' in row['components']}
    clips = {}
    for owner, _, fsm, _ in fsms:
        key = f'{level}-{owner}.json'
        if key not in animated:
            continue
        for state in fsm['states']:
            for action in state['actions']:
                if action['type'] not in ('Tk2dPlayAnimation', 'Tk2dPlayAnimationWithEvents', 'Tk2dPlayAnimationV2'):
                    continue
                params = action['params']
                target = params.get('gameObject') or {}
                if not (target.get('owner') or target.get('var') == 'Self'):
                    continue
                clip = params.get('clipName')
                if isinstance(clip, str) and clip:
                    clips.setdefault(key, set()).add(clip)
                elif isinstance(clip, dict) and clip.get('var'):
                    clips.setdefault(key, set()).update(
                        value for variable in (fsm.get('variables') or {}).values()
                        if isinstance(value := variable.get('value'), str) and value)
    return clips


def component_mesh_owners(mapping):
    return {row['go'] for row in mapping.get('mesh_renderer_audit', ())
            if 'tk2dSprite' in row['components'] and 'tk2dSpriteAnimator' in row['components'] and
            'BounceShroom' in row['components']}


def missing_animated_owners(missing, level, mapping):
    animated = {row['go'] for row in mapping.get('mesh_renderer_audit', ())
                if 'tk2dSprite' in row['components'] and 'tk2dSpriteAnimator' in row['components']}
    return {f'{level}-{item["owner"]}.json' for item in missing
            if f'{level}-{item["owner"]}.json' in animated}


def tk2d(only=()):
    from eastern_rooms import SOURCE, filled_name, scene_source
    from extract_room_tk2d import extract, lifecycle_animators, platform_animation_clips
    from scene_sources import saved_scenes
    from export_room_fsms import room_fsms
    from unity_tk2d_source import UnityClient
    failed = []
    for scene in only or dict.fromkeys((*LIST['tk2d'], *saved_scenes(ROOT / SOURCE))):
        row = LIST['tk2d'].get(scene)
        source = ROOT / scene_source(scene) / 'visuals'
        room_map = source / 'room-visuals-map.json'
        if not room_map.is_file():
            if row:
                print(f'{scene}: no room export at {source}', flush=True); failed.append(scene)
            continue
        try:
            mapping = json.loads(room_map.read_bytes())
            levels = {key.rsplit('-', 1)[0] for key in mapping['source_sha256'] if key.startswith('level')}
            npc_owners = set()
            animation_clips = {}
            if len(levels) == 1:
                level, = levels
                fsms, missing = room_fsms(source, level, ROOT / '_private/fsm-templates')
                npc_owners = npc_shop_owners(fsms, level, mapping)
                npc_owners |= missing_animated_owners(missing, level, mapping)
                animation_clips = self_animation_clips(fsms, level, mapping)
            fsm_owners = npc_owners | animation_clips.keys()
            component_owners = component_mesh_owners(mapping)
            if row is None:
                def read(name):
                    path = source / name
                    return json.loads(path.read_bytes()) if path.is_file() else {}
                if not (fsm_owners or component_owners or
                        lifecycle_animators(mapping, read, platform_animation_clips(mapping, read, source))):
                    continue
                row = dict(owners=(), actors=())
            if not (source / 'tk2d').resolve().is_relative_to(ROOT):
                staged = ROOT / '_private/minimum-obstacles' / filled_name(scene)
                if staged.exists() or not staged.resolve().is_relative_to(ROOT):
                    raise ValueError(f'Cannot stage a writable room export at {staged}')

                def link_or_copy(src, dst):
                    try:
                        os.link(src, dst)
                    except OSError:
                        shutil.copy2(src, dst)

                shutil.copytree(source.parent, staged, copy_function=link_or_copy)
                source = staged / 'visuals'
            extract(UnityClient(source), source, only_owners=set(row['owners']) | fsm_owners | component_owners,
                    fsm_actors=set(row['actors']) | fsm_owners, auto_animators=fsm_owners,
                    animation_clips={key: names for key, names in animation_clips.items()
                                     if key not in npc_owners})
        except Exception as error:  # one room must not stop the others
            print(f'{scene}: FAILED {error}', flush=True); failed.append(scene)
    return failed


def _prefab_part(job):
    import export_room_prefabs
    audit, rooms = job
    return export_room_prefabs.main(['--audit', str(audit), *rooms])


def prefabs():
    """Every room with room FSMs: a fixed list of 69 left 34 rooms (the False Knight's shockwaves, corpses, shots,
    spawned enemies) without the objects their FSMs create, unlike the developer data (2026-12-27)."""
    from concurrent.futures import ProcessPoolExecutor
    from room_fsm_scenes import ROOM_FSM_SCENES
    audit = ROOT / 'build/psp/logs/room-prefab-skips.json'
    audit.parent.mkdir(parents=True, exist_ok=True)
    rooms = [f'{scene}:{level}' for scene, level in ROOM_FSM_SCENES.items()]
    count = max(1, min(6, (os.cpu_count() or 2) - 1))
    parts = [(audit.with_name(f'room-prefab-skips-{index}.json'), rooms[index::count]) for index in range(count)]
    with ProcessPoolExecutor(max_workers=count) as pool:
        bad = any(list(pool.map(_prefab_part, parts)))
    skips = []
    for part, _rooms in parts:
        skips.extend(json.loads(part.read_text(encoding='utf-8'))['skips'])
        part.unlink()
    audit.write_text(json.dumps(dict(exporter='room-prefabs', skips=skips), indent=2) + '\n', encoding='utf-8')
    return ['prefabs'] if bad else []


if __name__ == '__main__':
    step = sys.argv[1] if len(sys.argv) > 1 else ''
    if step not in ('tk2d', 'prefabs'):
        sys.exit(__doc__)
    failed = tk2d(sys.argv[2:]) if step == 'tk2d' else prefabs()
    print(f'{step}: {len(failed)} failed {failed}', flush=True)
    sys.exit(1 if failed else 0)
