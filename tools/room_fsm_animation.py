"""tk2d clips of room-FSM objects (HFA1): the frames Tk2dPlayAnimation switches to, baked into the room atlas.

HK3DS keeps every scene object live; the PSP bakes room art, so an FSM that plays a clip on a tk2d object
(Shaman Talk/Turn, Bone Gate Open) needs that clip's frames in the room atlas and a table the game uses to swap
them into the object's baked draw. Libraries come from tk2d/manifest.json fsm_animators
(tools/supplement_fsm_animators.py); only rooms in tools/room_fsm_scenes.py are profiled.

Layout, little endian: 'HFA1', u32 objects, then per object
  u32 owner, u32 authored sprite, u32 default clip (index, 0xffffffff none), u32 play automatically, u32 clips,
  per clip: char name[32], f32 fps, u32 wrap mode (tk2d WrapMode), u32 loop start, u32 frames, u32 sprite[frames]
"""
import copy
import math
import re
import struct

from room_fsm_scenes import ROOM_FSM_SCENES
from scene_levers import identity, require

# tk2dSpriteAnimationClip.WrapMode: Loop, LoopSection, Once, PingPong, RandomFrame, RandomLoop, Single
SUPPORTED_WRAP = {0, 1, 2, 3, 6}


def enemy_part(key, mapping, read):
    """True when the GameObject or one of its parents has a HealthManager; an unknown object counts as an enemy's."""
    rows = {row['go']: row['components'] for row in mapping.get('mesh_renderer_audit', ())}
    if key not in rows:
        return True
    level = key.rsplit('-', 1)[0]
    try:
        for _ in range(32):
            if 'HealthManager' in rows.get(key, ()):
                return True
            # Unity lists the Transform first.
            transform = read(rows[key]['Transform'][0] if key in rows else
                             f"{level}-{read(key)['m_Components'][0]['m_Component']['m_PathID']}.json")
            father = transform['m_Father']['m_PathID']
            if not father:
                return False
            key = f"{level}-{read(f'{level}-{father}.json')['m_GameObject']['m_PathID']}.json"
    except FileNotFoundError:  # some exports lack a Transform (Prompt Marker, Geo Rock)
        pass
    return False


def artwork(mapping, source, read, admit=lambda row: True):
    import json
    promoted = mapping.get('scene') in ROOM_FSM_SCENES
    inventory = {row['go']: row for row in mapping['inventory']}
    profile, art, skipped = [], {}, []
    terrain_map = source.parent / 'terrain/terrain-map.json'
    if terrain_map.is_file():
        from psp.export_room_objects import lift_platform_links
        links = lift_platform_links(json.loads(terrain_map.read_bytes()),
                                    lambda key: read(key) if (source / key).is_file() else
                                    json.loads((terrain_map.parent / key).read_bytes()) if
                                    (terrain_map.parent / key).is_file() else None)
        parts = {owner for pair in links.values() for owner in pair}
        for key, row in inventory.items():
            if identity(key) in parts and row.get('sprite'):
                profile.append(dict(owner=identity(key), authored=row['sprite'], default=0xffffffff, play=0, clips=[]))
    by_renderer = {row['renderer']: row for row in mapping['inventory']} if mapping.get('touch_shakes') else {}
    tk2d_touches = {}
    def touch_link(touch):
        link = dict(trigger=identity(touch['trigger']))
        if 'audio' in touch:
            link['audio'] = touch['audio']
        if 'emitter' in touch:
            require(0 < touch['emit'] <= 1024, 'Invalid TouchShake burst count')
            link.update(emitter=identity(touch['emitter']), emit=touch['emit'])
        return link
    for touch in mapping.get('touch_shakes', ()):
        if 'tk2d_owner' in touch:
            tk2d_touches[touch['tk2d_owner']] = touch_link(touch)
            continue
        row = by_renderer.get(touch['renderer'])
        if not row or not row.get('sprite'):
            skipped.append((touch['trigger'], 'TouchShake renderer missing')); continue
        keys = touch['frames']
        require(0 < touch['fps'] <= 240 and 0 < len(keys) <= 64, 'Invalid TouchShake clip')
        for key in keys:
            art[key] = (source / mapping['sprites'][key], read(key))
        profile.append(dict(owner=identity(row['go']), authored=row['sprite'], default=0, play=0,
                            **touch_link(touch),
                            clips=[dict(name='TouchShake', fps=touch['fps'], wrap=2, loop_start=0, frames=keys)]))
    # Mecanim sprite Animators (tools/supplement_sprite_animators.py): the Shiny Item serializes a 1x1 empty sprite
    # and shows only its animated glint, so its draw starts on the clip's first frame and plays it by default.
    animators = source / 'sprite-animators.json'
    for entry in json.loads(animators.read_bytes()) if promoted and animators.is_file() else []:
        row = next((r for r in mapping['inventory'] if r['renderer'] == entry['renderer']), None)
        keys = [f['sprite'] for f in entry['frames']]
        if row is None or not keys or any(k not in mapping['sprites'] for k in keys) or len(keys) > 64:
            skipped.append((entry['go'], 'sprite animator')); continue
        row['sprite'] = keys[0]
        fps = len(keys) / entry['seconds'] if entry['seconds'] > 0 else entry['fps']
        profile.append(dict(owner=identity(entry['go']), authored=keys[0], default=0, play=1, skipped=skipped,
                            clips=[dict(name='', fps=float(fps), wrap=0 if entry['loop'] else 2, loop_start=0,
                                        frames=keys, index=0)]))
    path = source / 'tk2d/manifest.json'
    if not path.is_file():
        return profile, art
    supplement = json.loads(path.read_bytes())
    animators = {a['owner']: a for a in supplement.get('lifecycle_animators', ())}
    # Enemies the room FSMs run (fsm_actors, tools/export_room_fsm_actor_art.py) keep their clips in the
    # native/generic actor banks rather than the room FSM atlas.
    # People, gates, levers and chests are listed there too, but have no such bank: only an enemy (a HealthManager on
    # the object or above it) is left out, or they would stay on their first frame (2026-12-28).
    actors = {identity(key) for key in supplement.get('fsm_actors', ()) if enemy_part(key, mapping, read)}
    if promoted:
        for animator in supplement.get('fsm_animators', ()):
            existing = animators.get(animator['owner'], {})
            if animator.get('clips') and existing.get('clips'):
                animator = dict(animator, clips=sorted(set(existing['clips']) | set(animator['clips'])))
            if animator.get('clips') or animator['owner'] not in animators:
                animators[animator['owner']] = animator
    for animator in animators.values():
        if identity(animator['owner']) in actors:
            continue
        # Animators no room FSM plays a clip on (Crossroads_06's 55 decor animators) are not FSM objects: their art is
        # baked or animated natively, and some are split into several draws the table cannot swap.
        if 'clips' in animator and not animator['clips'] and not animator.get('lifecycle'):
            skipped.append((animator['owner'], 'no FSM clip')); continue
        row = inventory.get(animator['owner'])
        if row is None or not row.get('sprite') or not admit(row):
            skipped.append((animator['owner'], 'no baked renderer')); continue
        match = re.fullmatch(r'(.*)-sprite-(\d+)\.json', row['sprite'])
        require(match is not None, 'Invalid tk2d room sprite: ' + row['sprite'])
        collection_key, initial_id = match[1] + '.json', int(match[2])
        definitions = read(collection_key)['m_Structure']['spriteDefinitions']
        material = definitions[initial_id]['materialId']
        library = read(animator['library'])['m_Structure']
        # Only clips the FSMs play (tools/supplement_fsm_animators.py) and the default: a shared library
        # (Bone Gate's holds every gate and pillar clip, 100 frames) would otherwise fill the atlas.
        wanted = set(animator.get('clips') or ())
        clips = []
        for index, clip in enumerate(library['clips']):
            frames = clip.get('frames') or []
            if 'clips' in animator and clip['name'] not in wanted and index != animator['default_clip']:
                clips.append(None); continue
            ok = clip['name'] and frames and clip['fps'] > 0 and clip['wrapMode'] in SUPPORTED_WRAP and len(frames) <= 64
            keys, clip_art = [], {}
            for frame in frames if ok else ():
                ref = frame['spriteCollection']; sid = frame['spriteId']
                if ref['m_FileID'] != 0 or not collection_key.endswith('-' + str(ref['m_PathID']) + '.json') or \
                        not 0 <= sid < len(definitions):
                    ok = False; break
                d = definitions[sid]
                if d['complexGeometry'] or len(d['positions']) != 4 or len(d['uvs']) != 4 or d['materialId'] != material:
                    ok = False; break
                definition = copy.deepcopy(d); definition['materialId'] = 0
                key = match[1] + '-sprite-' + str(sid) + '.json'
                clip_art[key] = (source / mapping['sprites'][row['sprite']], dict(_tk2d_definition=definition, m_PixelsToUnits=1))
                keys.append(key)
            if not ok:
                if frames: skipped.append((animator['owner'], clip['name']))
                clips.append(None); continue
            art.update(clip_art)
            clips.append(dict(name=clip['name'], fps=float(clip['fps']), wrap=int(clip['wrapMode']),
                              loop_start=int(clip.get('loopStart') or 0), frames=keys, index=index))
        kept = [c for c in clips if c]
        if not kept:
            skipped.append((animator['owner'], 'no supported clip')); continue
        default = clips[animator['default_clip']] if 0 <= animator['default_clip'] < len(clips) else None
        entry = dict(owner=identity(animator['owner']), authored=row['sprite'], clips=kept,
                     default=kept.index(default) if default else 0xffffffff,
                     play=int(animator['play_automatically']), skipped=skipped)
        if default and animator['owner'] in tk2d_touches:
            entry.update(tk2d_touches[animator['owner']], tk2d=True)
        profile.append(entry)
    # Sprites the FSMs set by name (Tk2dSpriteSetId, tools/supplement_fsm_sprites.py): one-frame clips '#<name>' of the
    # object's own collection, which include/room_fsms.hpp plays when the action picks that sprite.
    for owner_key, names in (supplement.get('fsm_sprites', {}) if promoted else {}).items():
        if identity(owner_key) in actors:
            continue
        row = inventory.get(owner_key)
        if row is None or not row.get('sprite') or not admit(row):
            skipped.append((owner_key, 'sprite set: no baked renderer')); continue
        match = re.fullmatch(r'(.*)-sprite-(\d+)\.json', row['sprite'])
        require(match is not None, 'Invalid tk2d room sprite: ' + row['sprite'])
        collection_key, initial_id = match[1] + '.json', int(match[2])
        definitions = read(collection_key)['m_Structure']['spriteDefinitions']
        material = definitions[initial_id]['materialId']
        by_name = {d.get('name'): i for i, d in enumerate(definitions)}
        clips = []
        for name in names:
            sid = by_name.get(name)
            d = definitions[sid] if sid is not None else None
            if d is None or d['complexGeometry'] or len(d['positions']) != 4 or len(d['uvs']) != 4 or                     d['materialId'] != material or len(name) > 30:
                skipped.append((owner_key, 'sprite set: ' + name)); continue
            definition = copy.deepcopy(d); definition['materialId'] = 0
            key = match[1] + '-sprite-' + str(sid) + '.json'
            art[key] = (source / mapping['sprites'][row['sprite']], dict(_tk2d_definition=definition, m_PixelsToUnits=1))
            clips.append(dict(name='#' + name, fps=1.0, wrap=6, loop_start=0, frames=[key], index=len(clips)))
        if not clips:
            continue
        entry = next((e for e in profile if e['owner'] == identity(owner_key)), None)
        if entry:
            entry['clips'] += clips
        else:
            profile.append(dict(owner=identity(owner_key), authored=row['sprite'], clips=clips, default=0xffffffff,
                                play=0, skipped=skipped))
    return profile, art


def bind(profile, by_sprite, draws):
    def single(entry):
        selected = [d for d in draws if d['owner'] == entry['owner']]
        tiles = by_sprite.get(entry['authored'], [])
        return len(selected) == 1 and len(tiles) == 1 and selected[0]['sprite'] == tiles[0]
    split = [entry['owner'] for entry in profile if not single(entry)]
    if split:
        print(f'FSM animation: {len(split)} FSM actor(s) bake as several draws; their clips stay with the actor', flush=True)
    profile = [entry for entry in profile if entry['owner'] not in split]
    data = bytearray(struct.pack('<4sI', b'HFA1', len(profile)))
    for entry in profile:
        def sprite(key):
            tiles = by_sprite.get(key, [])
            require(len(tiles) == 1, 'FSM animation frame must occupy one whole atlas tile: ' + key)
            return tiles[0]
        authored = sprite(entry['authored'])
        selected = [d for d in draws if d['owner'] == entry['owner']]
        require(len(selected) == 1 and selected[0]['sprite'] == authored, f"FSM animated object {entry['owner']}: authored draw missing or split")
        clips = []
        for clip in entry['clips']:
            frames = [key for key in clip['frames'] if len(by_sprite.get(key, [])) == 1]
            if not frames:
                print(f"FSM animation: skipped unrepresentable clip for owner {entry['owner']}", flush=True)
                continue
            if len(frames) != len(clip['frames']):
                print(f"FSM animation: dropped {len(clip['frames']) - len(frames)} unrepresentable frame(s) for owner {entry['owner']}", flush=True)
            clips.append((clip, frames))
        data += struct.pack('<5I', entry['owner'], authored, entry['default'], entry['play'], len(clips))
        for clip, frames in clips:
            name = clip['name'].encode('utf-8')[:31]
            data += struct.pack('<32sfIII', name, clip['fps'], clip['wrap'], clip['loop_start'], len(frames))
            data += struct.pack(f"<{len(frames)}I", *(sprite(k) for k in frames))
    touches = [(e['owner'], e['trigger'], int(e.get('tk2d', False)), e.get('emitter', 0), e.get('emit', 0))
               for e in profile if 'trigger' in e]
    if touches:
        particles = any(link[3] for link in touches)
        version = 3 if particles else 2 if any(link[2] for link in touches) else 1
        data += struct.pack('<4sI', f'HTS{version}'.encode('ascii'), len(touches))
        for link in touches:
            fields = 5 if particles else version + 1
            data += struct.pack(f'<{fields}I', *link[:fields])
        audio_entries = [entry for entry in profile if 'trigger' in entry and 'audio' in entry]
        if audio_entries:
            data += struct.pack('<4sI', b'HTA1', len(audio_entries))
            for entry in audio_entries:
                cue = entry['audio']
                low, high = cue['pitch']
                require(0 < len(cue['choices']) <= 32 and 0 < low <= high <= 3
                        and 0 <= cue['gain'] <= 1, 'Invalid TouchShake audio cue')
                data += struct.pack('<3I3f', entry['owner'], len(cue['choices']), cue['positional'], cue['gain'], low, high)
                for asset, path_id, weight in cue['choices']:
                    name = asset.encode('ascii')
                    require(len(name) < 40 and bool(name) == bool(path_id) and 0 < weight <= 10
                            and math.isfinite(weight), 'Invalid TouchShake audio choice')
                    data += struct.pack('<40sIf', name, path_id, weight)
    return bytes(data)
