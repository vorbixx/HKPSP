"""Compile linked breakable effect sprites into the active room bank."""
import math

from convert_room_visuals import decode, sprite_tint
from room_tk2d_artwork import decode as decode_tk2d


def pole_clip(reference, objects, read, ref, image, texture):
    root = reference['root']
    slash = reference['field'] == 'slashEffectPrefab'
    parts = objects.get(root, {}).get('components', {})
    kinds = ('Transform', 'tk2dSprite', 'tk2dSpriteAnimator',
             'PlayMakerFSM' if slash else 'RecycleAfter2dtkAnimation')
    if not all(len(parts.get(kind, ())) == 1 for kind in kinds):
        return None
    transform_key, sprite_key, animator_key, recycle_key = (parts[kind][0] for kind in kinds)
    transform, sprite, animator, recycle = map(read, (transform_key, sprite_key, animator_key, recycle_key))
    if not all(data.get('m_Enabled', True) for data in (sprite, animator, recycle)):
        return None
    sprite, anim, lifecycle = (data['m_Structure'] for data in (sprite, animator, recycle))
    if anim['isRealtime'] or anim['spriteOverride']['m_PathID']:
        return None
    if not slash and (ref(recycle_key, lifecycle['spriteAnimator']) != animator_key or lifecycle['randomiseRotation'] or
                      not anim['playAutomatically'] or sprite['renderLayer'] != 0 or
                      any(transform['m_LocalRotation']['m_' + axis] for axis in 'XYZ')):
        return None
    library_key = ref(animator_key, anim['library'])
    clips = read(library_key)['m_Structure']['clips']
    if not 0 <= anim['defaultClipId'] < len(clips):
        return None
    clip = clips[anim['defaultClipId']]
    low, high = 0., 0.
    if slash:
        from convert_decor_effects import slash_clip_name
        name = slash_clip_name(lifecycle['fsm'])
        clip = next((candidate for candidate in clips if candidate['name'] == name), None)
        if clip is None:
            return None
        owner = read(reference['component'])['m_Structure']
        low, high = sorted(math.radians(owner[field]) for field in ('slashAngleMin', 'slashAngleMax'))
    frames, fps = clip['frames'], clip['fps']
    if clip['wrapMode'] != 2 or not (1 <= len(frames) <= 64 and 0 < fps <= 240 and len(frames)/fps <= 60):
        return None
    scale = [transform['m_LocalScale']['m_' + axis.upper()] * sprite['_scale'][axis] for axis in 'xy']
    if slash:
        scale[0] = sprite['_scale']['x']
    rgba = [sprite['_color'][channel] for channel in 'rgba']
    if not all(math.isfinite(value) for value in (*scale, *rgba)) or min(scale) <= 0:
        return None
    decoded, atlases = [], {}
    for frame in frames:
        if frame.get('triggerEvent'):
            return None
        collection_key = ref(library_key, frame['spriteCollection'])
        if collection_key not in atlases:
            collection = read(collection_key)['m_Structure']
            if len(collection['textures']) != 1:
                return None
            atlases[collection_key] = collection, texture(ref(collection_key, collection['textures'][0]))
        collection, atlas = atlases[collection_key]
        definitions = collection['spriteDefinitions']
        if not 0 <= frame['spriteId'] < len(definitions):
            return None
        bitmap, bounds = decode_tk2d(atlas, {'_tk2d_definition': definitions[frame['spriteId']]})
        decoded.append((bitmap, tuple(value * scale[index % 2] for index, value in enumerate(bounds))))
    first = None
    for index, (bitmap, bounds) in enumerate(decoded):
        tile = image(('pole-clip', root, index), bitmap, bounds)
        if index == 0:
            first = tile
        elif tile != first + index:
            raise ValueError('Noncontiguous pole clip: ' + root)
    values = [0.] * 60
    values[7:9], values[11:13] = [len(frames)/fps] * 2, [1., 1.]
    values[46:50], values[50] = rgba, fps
    values[9:11] = [low, high]
    return dict(source=root, owner=root, sprite=first, tiles=len(frames), count=1,
                rate=0, values=values, cone=[0.] * 11, bases=[0.] * 12,
                axes=[0.] * 18, shape_origins=[0.] * 9, shape=16 if slash else 15, visual=True,
                sorting=[0, sprite['renderLayer']])


def spell_emitter(reference, objects, read, ref, image, texture, ambient):
    root = reference['root']
    if root not in objects:
        return None
    parts = objects[root]['components']
    if not all(parts.get(k) for k in ('Transform', 'AutoRecycleSelf', 'RandomRotationRange')):
        return None
    root_transform = read(parts['Transform'][0])
    if any(root_transform['m_LocalScale']['m_' + a] != 1 for a in 'XYZ'):
        return None
    if any(not read(parts[k][0]).get('m_Enabled', True) for k in ('AutoRecycleSelf', 'RandomRotationRange')):
        return None
    sprites = [row for row in objects.values() if root in row['owners'] and
               row['components'].get('SpriteRenderer')]
    if len(sprites) != 1 or len(sprites[0]['owners']) != 2:
        return None
    row = sprites[0]
    if not read(row['go']).get('m_IsActive', True):
        return None
    transform = read(row['components']['Transform'][0])
    # This admission covers static billboard prefabs, not animated actors.
    if (set(row['components']) - {'GameObject', 'Transform', 'SpriteRenderer'} or
            any(transform['m_LocalPosition']['m_' + a] != 0 for a in 'XYZ') or
            any(transform['m_LocalRotation']['m_' + a] != 0 for a in 'XYZ')):
        return None
    recycle = read(parts['AutoRecycleSelf'][0])['m_Structure']
    rotation = read(parts['RandomRotationRange'][0])['m_Structure']
    life, low, high = recycle['timeToWait'], rotation['min'], rotation['max']
    scale = [transform['m_LocalScale']['m_' + a] for a in 'XY']
    if (recycle.get('afterEvent', 0) or recycle.get('isRealtime', False) or
            not all(math.isfinite(v) for v in (life, low, high, *scale)) or
            life <= 0 or life > 60 or high < low or min(scale) <= 0):
        raise ValueError('Invalid static spell-hit prefab: ' + root)
    renderer_key = row['components']['SpriteRenderer'][0]
    renderer = read(renderer_key)
    if not renderer.get('m_Enabled', True):
        return None
    if renderer.get('m_FlipX', False) or renderer.get('m_FlipY', False):
        return None
    sprite_key = ref(renderer_key, renderer['m_Sprite'])
    sprite = read(sprite_key)
    bitmap, bounds = decode(texture(ref(sprite_key, sprite['m_RD']['m_Texture'])), sprite)
    bounds = tuple(v * scale[i % 2] for i, v in enumerate(bounds))
    identifier = image(('spell-hit', root), bitmap, bounds)
    materials = [read(ref(renderer_key, p)) for p in renderer['m_Materials'] if p['m_PathID']]
    values = [0.] * 60
    values[7:9], values[11:13] = [life, life], [1., 1.]
    values[46:50] = sprite_tint(renderer['m_Color'], materials, ambient)
    # SpawnSpellHitEffect overwrites world depth after the prefab's OnEnable.
    values[2], values[9], values[10] = .0031, math.radians(low), math.radians(high)
    return dict(source=root, owner=root, sprite=identifier, tiles=1, count=1,
                rate=0, values=values, cone=[0.] * 11, bases=[0.] * 12,
                axes=[0.] * 18, shape_origins=[0.] * 9, shape=14, visual=True,
                sorting=[renderer['m_SortingLayer'], renderer['m_SortingOrder']])
