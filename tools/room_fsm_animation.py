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
import re
import struct

from room_fsm_scenes import ROOM_FSM_SCENES
from scene_levers import identity, require

# tk2dSpriteAnimationClip.WrapMode: Loop, LoopSection, Once, PingPong, RandomFrame, RandomLoop, Single
SUPPORTED_WRAP = {0, 1, 2, 3, 6}


def artwork(mapping, source, read):
    if mapping.get('scene') not in ROOM_FSM_SCENES:
        return [], {}
    import json
    inventory = {row['go']: row for row in mapping['inventory']}
    profile, art, skipped = [], {}, []
    # Mecanim sprite Animators (tools/supplement_sprite_animators.py): the Shiny Item serializes a 1x1 empty sprite
    # and shows only its animated glint, so its draw starts on the clip's first frame and plays it by default.
    animators = source / 'sprite-animators.json'
    for entry in json.loads(animators.read_bytes()) if animators.is_file() else []:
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
    for animator in supplement.get('fsm_animators', []):
        # Animators no room FSM plays a clip on (Crossroads_06's 55 decor animators) are not FSM objects: their art is
        # baked or animated natively, and some are split into several draws the table cannot swap.
        if 'clips' in animator and not animator['clips']:
            skipped.append((animator['owner'], 'no FSM clip')); continue
        row = inventory.get(animator['owner'])
        if row is None or not row.get('sprite'):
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
            keys = []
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
                art[key] = (source / mapping['sprites'][row['sprite']], dict(_tk2d_definition=definition, m_PixelsToUnits=1))
                keys.append(key)
            if not ok:
                if frames: skipped.append((animator['owner'], clip['name']))
                clips.append(None); continue
            clips.append(dict(name=clip['name'], fps=float(clip['fps']), wrap=int(clip['wrapMode']),
                              loop_start=int(clip.get('loopStart') or 0), frames=keys, index=index))
        kept = [c for c in clips if c]
        if not kept:
            skipped.append((animator['owner'], 'no supported clip')); continue
        default = clips[animator['default_clip']] if 0 <= animator['default_clip'] < len(clips) else None
        profile.append(dict(owner=identity(animator['owner']), authored=row['sprite'], clips=kept,
                            default=kept.index(default) if default else 0xffffffff,
                            play=int(animator['play_automatically']), skipped=skipped))
    # Sprites the FSMs set by name (Tk2dSpriteSetId, tools/supplement_fsm_sprites.py): one-frame clips '#<name>' of the
    # object's own collection, which include/room_fsms.hpp plays when the action picks that sprite.
    for owner_key, names in supplement.get('fsm_sprites', {}).items():
        row = inventory.get(owner_key)
        if row is None or not row.get('sprite'):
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
    data = bytearray(struct.pack('<4sI', b'HFA1', len(profile)))
    for entry in profile:
        def sprite(key):
            tiles = by_sprite.get(key, [])
            require(len(tiles) == 1, 'FSM animation frame must occupy one whole atlas tile: ' + key)
            return tiles[0]
        authored = sprite(entry['authored'])
        selected = [d for d in draws if d['owner'] == entry['owner']]
        require(len(selected) == 1 and selected[0]['sprite'] == authored, f"FSM animated object {entry['owner']}: authored draw missing or split")
        data += struct.pack('<5I', entry['owner'], authored, entry['default'], entry['play'], len(entry['clips']))
        for clip in entry['clips']:
            name = clip['name'].encode('utf-8')[:31]
            data += struct.pack('<32sfIII', name, clip['fps'], clip['wrap'], clip['loop_start'], len(clip['frames']))
            data += struct.pack(f"<{len(clip['frames'])}I", *(sprite(k) for k in clip['frames']))
    return bytes(data)
