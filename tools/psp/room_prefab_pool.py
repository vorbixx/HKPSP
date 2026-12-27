"""Pooled instances of the prefabs a room's FSMs spawn (CreateObject / SpawnObjectFromGlobalPool) without a scene twin.

Unity instantiates (or takes from ObjectPool) a fresh copy of the prefab each time; the PSP keeps a small fixed pool
per prefab instead. Every instance is a copy of the prefab's hierarchy with new object ids (from BASE up), its own
copies of the prefab's FSMs (object references inside them remapped to the instance) and object rows flagged 128
(pooled instance) whose root starts inactive. room-spawns.bin lists each instance under the prefab's (asset, path id);
the runtime spawns the first inactive one, so up to COUNT copies of a prefab can be alive at once.

Input: <room visuals>/prefabs/manifest.json and the prefab component JSON next to it (tools/supplement_spawn_prefabs.py).
"""
import copy
import functools
import heapq
import json
import math
import os
from pathlib import Path

import export_room_fsms as erf
import fsm_body_kinds
from compile_fsm_table import Table

TEMPLATES = Path(os.environ.get('HKPSP_FSM_TEMPLATES') or
                 Path(__file__).resolve().parents[2] / '_private/fsm-templates')

BASE = 60000      # object ids of pooled instances; scene path ids of shipped rooms stay far below
COUNT = 6         # live copies per prefab (Fungus2_04: 3 turrets, a spore lives up to 4.8 s, one shot per ~4 s)
TIMED_POOL_BUDGET = 512 * 1024
POOLED = 128      # HRO2 flag: pooled prefab instance


def _id(key):
    return int(key.rsplit('-', 1)[1].split('.')[0])


def _collider(folder, components):
    """(bounds around the prefab origin, is trigger) of its Circle/Box collider, or None."""
    for kind in ('CircleCollider2D', 'BoxCollider2D'):
        for key in components.get(kind) or []:
            p = folder / key
            if not p.is_file():
                continue
            c = json.loads(p.read_text(encoding='utf-8'))
            off = c.get('m_Offset') or {}
            ox, oy = float(off.get('m_X', 0)), float(off.get('m_Y', 0))
            if kind == 'CircleCollider2D':
                hx = hy = float(c.get('m_Radius', .5))
            else:
                size = c.get('m_Size') or {}
                hx, hy = float(size.get('m_X', 1)) / 2, float(size.get('m_Y', 1)) / 2
            return [ox - hx, oy - hy, ox + hx, oy + hy], bool(c.get('m_IsTrigger'))
    return None


def _child_pose(folder, components, parent):
    """(x, y, a, b, c, d) of a prefab node in the root's space: its place and the 2x2 matrix for its own children.
    The root is the origin with its own scale and angle left out: the runtime applies those to the whole copy."""
    if parent is None:
        return 0.0, 0.0, 1.0, 0.0, 0.0, 1.0
    t = {}
    for kind in ('Transform', 'RectTransform'):
        for key in components.get(kind) or []:
            if (folder / key).is_file():
                t = json.loads((folder / key).read_text(encoding='utf-8'))
    p, s, q = t.get('m_LocalPosition') or {}, t.get('m_LocalScale') or {}, t.get('m_LocalRotation') or {}
    x, y = float(p.get('m_X', 0)), float(p.get('m_Y', 0))
    sx, sy = float(s.get('m_X', 1)), float(s.get('m_Y', 1))
    angle = 2 * math.atan2(float(q.get('m_Z', 0)), float(q.get('m_W', 1)))
    cos, sin = math.cos(angle), math.sin(angle)
    px, py, a, b, c, d = parent
    return (px + a * x + b * y, py + c * x + d * y, (a * cos + b * sin) * sx, (b * cos - a * sin) * sy,
            (c * cos + d * sin) * sx, (d * cos - c * sin) * sy)


# Sorting-layer ordinal of the camera vignette split (psp/src/game_loop.cpp vignetteSplit).
OVER_LAYER = 13




def _event_registers(folder, components):
    out = []
    for key in components.get('EventRegister') or []:
        path = folder / key
        if not path.is_file():
            continue
        data = json.loads(path.read_text(encoding='utf-8'))
        if not data.get('m_Enabled', True):
            continue
        data = data.get('m_Structure', data)
        event = str(data.get('subscribedEvent') or '').strip()
        if not event:
            continue
        target = (data.get('targetFsm') or {}).get('m_PathID', 0)
        out.append((int(target or 0), event))
    return out
def _component(folder, components, kind):
    """m_Structure of the node's first component of this kind, or None."""
    for key in components.get(kind) or []:
        p = folder / key
        if p.is_file():
            d = json.loads(p.read_text(encoding='utf-8'))
            return d.get('m_Structure', d)
    return None


@functools.lru_cache(maxsize=None)
def _library_clips(asset, obj):
    """[(name, frames, fps, wrap mode)] of a tk2d animation library, read from the original game files."""
    import transcode_anim_libraries as tal
    import transcode_room
    src = _original(str(transcode_room.source_root()))
    return [(c['name'], len(c['frames']), float(c['fps']), int(c['wrapMode']))
            for c in src.load(asset).objects[obj].read_typetree()['clips']]


@functools.lru_cache(maxsize=None)
def _original(root):
    import transcode_anim_libraries as tal
    return tal.Original(Path(root))


def _ref_asset(asset, ref):
    """Asset file of a PPtr serialized in `asset` (FileID 0: the file itself, N: its N-th external)."""
    fid = int(ref.get('m_FileID', 0))
    if not fid:
        return asset
    ext = json.loads((TEMPLATES / f'{asset}-externals.json').read_text(encoding='utf-8'))
    return ext[fid - 1] if fid <= len(ext) else None


def visual(folder, asset, components):
    """The pooled root's tk2d presentation and DamageHero (decompiled tk2dSpriteAnimator, RecycleAfter2dtkAnimation,
    DamageHero), or None when its library has no bank (fsm_body_kinds.bank_stem):
    dict(bank, clip, seconds, flags, damage, hazard, sx, sy). flags: 1 playAutomatically, 2 RecycleAfter2dtkAnimation,
    4 its randomiseRotation, 8 a DamageHero, 16 the default clip plays once (tk2d WrapMode.Once), 32 RandomScale,
    64 its scaleOnEnable, 128 WaveEffectControl, 256 ParticleSystemAutoRecycle, 512 / 1024 wave doNotRecycle /
    isRealtime, 2048 DebrisParticle (scale_min / max are its scaleMin / Max), 4096 FinishingRigidBody, 8192
    PushableRubble, 16384 AutoRecycleSelf after a time; with any of the last four, 'body' (room_spawns HRPD)."""
    zap = _component(folder, components, 'MegaJellyZap')
    if zap is not None:
        damage = _component(folder, components, 'DamageHero') or {}
        return dict(bank='', clip='', seconds=0.0, flags=0, enabled=False,
                    damage=int(damage.get('damageDealt', 0)),
                    hazard=int(damage.get('hazardType', 1)), sx=1.0, sy=1.0,
                    scale_min=1.0, scale_max=1.0, wave_accel=0.0, wave_scale=1.0,
                    zap=True)
    anim = _component(folder, components, 'tk2dSpriteAnimator')
    renderer = _component(folder, components, 'SpriteRenderer')
    enabled = True
    if anim:
        lib = anim.get('library') or {}
        lib_asset = _ref_asset(asset, lib)
        stem = fsm_body_kinds.bank_stem(lib_asset, int(lib.get('m_PathID', 0))) if lib_asset else None
        if not stem:
            return None
        clips = _library_clips(lib_asset, int(lib['m_PathID']))
        cid = int(anim.get('defaultClipId', 0))
        name, frames, fps, wrap = clips[cid] if 0 <= cid < len(clips) else ('', 0, 0.0, 0)
        stem = fsm_body_kinds.bank_stem(lib_asset, int(lib['m_PathID']), name)
        if not stem:
            return None
        play = bool(anim.get('playAutomatically'))
        sprite = _component(folder, components, 'tk2dSprite') or {}
        scale = sprite.get('_scale') or {}
    elif renderer:
        # A SpriteRenderer: its sprite as a single-frame clip of an effect bank (fsm_body_kinds.sprite_bank).
        ref = renderer.get('m_Sprite') or {}
        sprite_asset = _ref_asset(asset, ref)
        stem = fsm_body_kinds.sprite_bank(sprite_asset, int(ref.get('m_PathID', 0))) if sprite_asset else None
        if not stem:
            return None
        name, frames, fps, wrap, play, scale = _sprite_name(sprite_asset, int(ref['m_PathID'])), 1, 1.0, 1, True, {}
        enabled = bool(renderer.get('m_Enabled', True))
    elif components.get('DebrisParticle') and _component(folder, components, 'tk2dSprite') is not None:
        # DebrisParticle (decompiled OnEnable): one of randomSpriteIds of its tk2d collection, each a single-frame clip
        # of an effect bank (fsm_body_kinds.collection_bank). Without randomSpriteIds it keeps its own sprite: not
        # pooled (no such prefab is spawned by a room FSM yet).
        debris = _component(folder, components, 'DebrisParticle') or {}
        sprite = _component(folder, components, 'tk2dSprite')
        coll = sprite.get('collection') or {}
        coll_asset = _ref_asset(asset, coll)
        ids = [str(n) for n in debris.get('randomSpriteIds') or ()]
        if not ids or not coll_asset or len(ids) > 4:
            return None
        stems = {fsm_body_kinds.collection_bank(coll_asset, int(coll.get('m_PathID', 0)), n) for n in ids}
        if len(stems) != 1 or None in stems:
            return None
        stem, name, frames, fps, wrap, play, scale = stems.pop(), ids[0], 1, 1.0, 1, True, sprite.get('_scale') or {}
    elif components.get('ParticleSystemAutoRecycle') and components.get('ParticleSystem'):
        # No renderer of its own: a particle prefab (Dust Hit Plume R) that recycles when its system has finished;
        # its emitters are HRE1 records of the copy (export_room_objects.pooled_candidates).
        stem, name, frames, fps, wrap, play, scale = '', '', 0, 0.0, 0, False, {}
    elif components.get('ParticleSystem'):
        # Standalone particle prefabs are also emitted through HRE1; the pool row keeps their source objects alive.
        stem, name, frames, fps, wrap, play, scale = '', '', 0, 0.0, 0, False, {}
    elif components.get('DamageHero') and components.get('PlayMakerFSM') and _collider(folder, components):
        stem, name, frames, fps, wrap, play, scale = '', '', 0, 0.0, 0, False, {}
        enabled = False
    else:
        return None
    recycle = _component(folder, components, 'RecycleAfter2dtkAnimation')
    recycle = recycle if recycle is not None else ({} if components.get('RecycleAfter2dtkAnimation') else None)
    wave = _component(folder, components, 'WaveEffectControl') if renderer else None
    auto = bool(components.get('ParticleSystemAutoRecycle'))  # no serialized fields: its component data is {}
    damage = _component(folder, components, 'DamageHero')
    rscale = _component(folder, components, 'RandomScale')
    debris = _component(folder, components, 'DebrisParticle') if components.get('DebrisParticle') else None
    finish = _component(folder, components, 'FinishingRigidBody')
    selfrec = _component(folder, components, 'AutoRecycleSelf')
    push = bool(components.get('PushableRubble'))  # no serialized fields
    timed = selfrec is not None and int(selfrec.get('afterEvent', 0)) == 0 and float(selfrec.get('timeToWait', 0)) > 0
    flags = ((1 if play else 0) | (2 if recycle is not None else 0) | (4 if recycle and recycle.get('randomiseRotation') else 0) |
             (8 if damage else 0) | (16 if wrap == 2 else 0) | (32 if rscale else 0) |
             (64 if rscale and rscale.get('scaleOnEnable') else 0) | (128 if wave else 0) | (256 if auto else 0) |
             (512 if wave and wave.get('doNotRecycle') else 0) | (1024 if wave and wave.get('isRealtime') else 0) |
             (2048 if debris is not None else 0) | (4096 if finish is not None else 0) | (8192 if push else 0) |
             (16384 if timed else 0))
    out = dict(bank=stem, clip=name, seconds=frames / fps if fps > 0 else 0.0, flags=flags, enabled=enabled,
               damage=int(damage.get('damageDealt', 0)) if damage else 0,
               hazard=int(damage.get('hazardType', 1)) if damage else 0,
               sx=float(scale.get('x', 1)), sy=float(scale.get('y', 1)),
               scale_min=float(rscale.get('minScale', 1)) if rscale else 1.0,
               scale_max=float(rscale.get('maxScale', 1)) if rscale else 1.0,
               wave_accel=float(wave.get('accelStart', 5)) if wave else 0.0,
               wave_scale=float(wave.get('scaleMultiplier', 1)) if wave else 1.0)
    if debris is not None:
        out.update(scale_min=float(debris.get('scaleMin', 1)), scale_max=float(debris.get('scaleMax', 1)))
    bullet = _component(folder, components, 'EnemyBullet')
    orb = _component(folder, components, 'SoulOrb')
    if orb is not None:
        rigid = _component(folder, components, 'Rigidbody2D')
        if rigid is not None:
            out['orb'] = (float(rigid['m_LinearDamping']), float(orb['stretchFactor']), float(orb['stretchMinY']),
                          float(orb['stretchMaxX']), float(orb['scaleModifierMin']), float(orb['scaleModifierMax']),
                          int(bool(orb['awardSoul'])) | (int(bool(orb['dontRecycle'])) << 1))
    if bullet is not None and anim:
        impact = next((clip for clip in clips if clip[0] == 'Impact'), None)
        if impact and impact[2] > 0 and fsm_body_kinds.bank_has_clip(stem, lib_asset, int(lib['m_PathID']), 'Impact'):
            audio = bullet['impactSound']['Clip']
            out['bullet'] = (float(bullet['scaleMin']), float(bullet['scaleMax']), float(bullet['stretchFactor']),
                             float(bullet['stretchMinX']), float(bullet['stretchMaxY']), (impact[1] - 1) / impact[2],
                             _ref_asset(asset, audio), int(audio['m_PathID']))
    if flags & (2048 | 4096 | 8192 | 16384):
        # Body extras (room_spawns HRPD): DebrisParticle sprites, startZ, blackChance; FinishingRigidBody; AutoRecycleSelf
        # TIME; the Rigidbody2D mass and angular drag and the BoxCollider2D (size, offset) for its rotational inertia.
        body = _component(folder, components, 'Rigidbody2D') or {}
        box = _component(folder, components, 'BoxCollider2D') or {}
        size, off = box.get('m_Size') or {}, box.get('m_Offset') or {}
        out['body'] = dict(
            sprites=[str(n) for n in (debris or {}).get('randomSpriteIds') or ()],
            start_z=float((debris or {}).get('startZ', 0)), black=float((debris or {}).get('blackChance', 0)),
            wait=float((finish or {}).get('waitDuration', 0)), shrink=float((finish or {}).get('shrinkDuration', 0)),
            conclusion=int((finish or {}).get('conclusion', 0)), persist=bool((finish or {}).get('persistOffScreen')),
            auto_time=float(selfrec.get('timeToWait', 0)) if timed else 0.0,
            mass=float(body.get('m_Mass', 1)), angular_drag=float(body.get('m_AngularDamping', body.get('m_AngularDrag', .05))),
            box=(float(size.get('m_X', 0)), float(size.get('m_Y', 0)), float(off.get('m_X', 0)), float(off.get('m_Y', 0))))
    return out


@functools.lru_cache(maxsize=None)
def _sprite_name(asset, obj):
    """m_Name of a Unity Sprite in the original game files (the effect bank's clip name)."""
    import transcode_room
    return _original(str(transcode_room.source_root())).load(asset).objects[obj].read().m_Name


def root_scale(folder, components):
    transform = _component(folder, components, 'Transform') or {}
    scale = transform.get('m_LocalScale') or {}
    return float(scale.get('m_X', scale.get('x', 1))), float(scale.get('m_Y', scale.get('y', 1)))


def scaled_visuals(manifests):
    for path in manifests:
        for ref, entry in json.loads(path.read_text(encoding='utf-8')).items():
            components = entry['tree'][0]['components']
            axes = root_scale(path.parent, components)
            if max(map(abs, axes)) <= 1:
                continue
            look = visual(path.parent, ref.rsplit(':', 1)[0], components)
            if look and look['bank']:
                yield dict(look, root_scale=axes)


def visual_rows(rows):
    """Visual rows of the pooled instance roots (room_spawns.pack visuals)."""
    return [dict(r['visual'], owner=r['owner']) for r in rows if r.get('visual')]


def _remap(v, ids, asset=None):
    """asset: the prefab's file. Path ids are unique only inside one file: a clip or prefab of another file can have
    the number of an object of this prefab and must keep it (28 sounds of seven rooms were lost that way)."""
    if isinstance(v, dict):
        if isinstance(v.get('go'), int) and v['go'] in ids and len(v) <= 2 and not v.get('file') and v.get('asset') in (None, '', asset):
            return dict(v, go=ids[v['go']])
        return {k: _remap(x, ids, asset) for k, x in v.items()}
    if isinstance(v, list):
        return [_remap(x, ids, asset) for x in v]
    return v


SPAWN_ACTIONS = ('CreateObject', 'SpawnObjectFromGlobalPool')


def spawn_targets(fsm, action):
    """All prefab references in a spawn action, including non-gameObject fields and variables."""
    from component_fields import SPAWN_FIELDS, references

    params = action.get('params') or {}
    variables = {}
    for name, variable in (fsm.get('variables') or {}).items():
        if variable.get('type') in ('gameobject', 'object'):
            variables[name] = [variable.get('value')]
    for field in SPAWN_FIELDS & params.keys():
        yield from references(params[field], variables)


def spawn_target(fsm, action):
    """The prefab a spawn action names, directly or through an FSM variable (a Colosseum cage keeps its enemy in
    "Corpse to Instantiate")."""
    return next(spawn_targets(fsm, action), {})


def spawns_prefab(room, asset, pid):
    from component_fields import TIMED_ROOM_SPAWNS

    for _owner, _name, fsm, _source in room:
        for _state, action in _actions(fsm):
            if action['type'] not in SPAWN_ACTIONS and action['type'] not in TIMED_ROOM_SPAWNS:
                continue
            if any(target.get('go') == pid and target.get('asset') == asset
                   for target in spawn_targets(fsm, action)):
                return True
    return False


def _actions(fsm):
    for st in fsm.get('states') or ():
        for a in st.get('actions') or ():
            if isinstance(a, dict) and a.get('enabled', True):
                yield st, a


def _int_max(fsm, value):
    """Largest value an int parameter can hold in this FSM: a constant, or a variable's initial value and every
    constant SetIntValue / RandomInt (max, or its max variable) writes into it. None when unknown."""
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        return int(value)
    if not (isinstance(value, dict) and isinstance(value.get('var'), str)):
        return None
    name = value['var']
    var = (fsm.get('variables') or {}).get(name) or {}
    best = int(var['value']) if var.get('type') == 'int' and isinstance(var.get('value'), (int, float)) else None
    for _st, a in _actions(fsm):
        p = a.get('params') or {}
        got = None
        if a['type'] == 'SetIntValue' and (p.get('intVariable') or {}).get('var') == name:
            got = p.get('intValue') if isinstance(p.get('intValue'), (int, float)) else None
        elif a['type'] == 'RandomInt' and (p.get('storeResult') or {}).get('var') == name:
            hi = p.get('max')
            if isinstance(hi, dict) and isinstance(hi.get('var'), str) and hi['var'] != name:
                hi = _int_max(fsm, hi)
            if isinstance(hi, (int, float)):
                got = int(hi) - (0 if p.get('inclusiveMax') else 1)
        if got is not None:
            best = int(got) if best is None else max(best, int(got))
    return best


def _count_up(fsm, st):
    """Spawns of a loop that counts up: the spawning state finishes into a state that adds 1 to an int variable and
    leaves once it reaches a constant (FK Floor Control: Spawn Rubble, Loop Check IntAdd Counter 1, IntCompare
    Counter 100 equal/greater END). The constant less the lowest start value; 0 when no such loop."""
    nxt = {t.get('to') for t in st.get('transitions') or () if t.get('event') == 'FINISHED'}
    best = 0
    for other in fsm.get('states') or ():
        if other.get('name') not in nxt:
            continue
        acts = [a for a in other.get('actions') or () if isinstance(a, dict) and a.get('enabled', True)]
        added = {(a.get('params') or {}).get('intVariable', {}).get('var') for a in acts
                 if a['type'] == 'IntAdd' and (a.get('params') or {}).get('add') == 1}
        for a in acts:
            p = a.get('params') or {}
            var, top = (p.get('integer1') or {}).get('var'), p.get('integer2')
            if a['type'] != 'IntCompare' or var not in added or not isinstance(top, (int, float)):
                continue
            transitions = {t['event']: t['to'] for t in other.get('transitions') or ()}
            below, equal, above = (transitions.get((p.get(k) or {}).get('event'))
                                   for k in ('lessThan', 'equal', 'greaterThan'))
            spawn = st.get('name')
            if not ((equal and equal != spawn and above and above != spawn)
                    or (below == spawn and equal != spawn and above != spawn)):
                continue
            starts = [v for v in (_int_value(fsm, var), *_int_writes(fsm, var)) if v is not None]
            best = max(best, int(top) - min(starts or [0]))
    return best


def _int_value(fsm, name):
    var = (fsm.get('variables') or {}).get(name) or {}
    return int(var['value']) if var.get('type') == 'int' and isinstance(var.get('value'), (int, float)) else None


def _int_writes(fsm, name):
    """Constants SetIntValue writes into an int variable."""
    return [int(p['intValue']) for _s, a in _actions(fsm) for p in [a.get('params') or {}]
            if a['type'] == 'SetIntValue' and (p.get('intVariable') or {}).get('var') == name
            and isinstance(p.get('intValue'), (int, float))]


def series_bound(fsms, asset, pid):
    """Copies one spawn loop can make: a state spawning (asset, pid) that counts an int variable down by one per
    spawn (FK Barrel Summon: Spawn, IntOperator Spawns - 1, Check Spawns) makes as many as the largest value any FSM
    puts in that variable (FalseyControl R Attack Antic: SetFsmInt summon Spawns 8); one that counts up to a constant
    makes that many (_count_up: FK Floor Control rubble, 100 small and 50 large). 0 when no such loop."""
    best = 0
    for fsm in fsms:
        for st, a in _actions(fsm):
            if a['type'] not in SPAWN_ACTIONS:
                continue
            if not any(g.get('go') == pid and g.get('asset') == asset for g in spawn_targets(fsm, a)):
                continue
            best = max(best, _count_up(fsm, st))
            for b in st.get('actions') or ():
                p = b.get('params') or {}
                if not (isinstance(b, dict) and b.get('enabled', True) and b['type'] == 'IntOperator'):
                    continue
                if p.get('operation') != 1 or p.get('integer2') != 1:
                    continue
                var = (p.get('integer1') or {}).get('var')
                if not var or (p.get('storeResult') or {}).get('var') != var:
                    continue
                n = _int_max(fsm, {'var': var}) or 0
                for other in fsms:
                    for _s, c in _actions(other):
                        q = c.get('params') or {}
                        if c['type'] == 'SetFsmInt' and q.get('fsmName') == fsm.get('fsm') and q.get('variableName') == var:
                            n = max(n, _int_max(other, q.get('setValue')) or 0)
                best = max(best, n)
    return best


def _event(value):
    return value.get('event') if isinstance(value, dict) else value


def _time(fsm, value):
    if isinstance(value, dict):
        value = (fsm.get('variables', {}).get(value.get('var')) or {}).get('value')
    return max(0, value) if isinstance(value, (int, float)) and math.isfinite(value) else 0


def _timed_graph(fsm, longest=False):
    graph = {state['name']: [] for state in fsm.get('states') or () if 'name' in state}
    waits = {}
    for state, action in _actions(fsm):
        params = action.get('params') or {}
        keys = {'Wait': ('time', 'time'), 'WaitRandom': ('timeMin', 'timeMax'),
                'RandomWait': ('min', 'max')}.get(action['type'])
        if keys:
            ends = [_time(fsm, params.get(key)) for key in keys]
            waits.setdefault((state.get('name'), _event(params.get('finishEvent')) or 'FINISHED'), []).append(
                (max if longest else min)(ends))
        else:
            for value in params.values():
                if isinstance(value, dict) and value.get('event'):
                    waits.setdefault((state.get('name'), value['event']), []).append(0)
    for state in fsm.get('states') or ():
        for transition in state.get('transitions') or ():
            target = transition.get('to')
            if target in graph:
                durations = waits.get((state['name'], transition.get('event')), [0])
                graph[state['name']].append((target, (max if longest else min)(durations)))
    return graph


def _spawn_interval(fsm, targets):
    graph = _timed_graph(fsm)
    queue = [(delay, target) for source in targets for target, delay in graph.get(source, ())]
    heapq.heapify(queue)
    seen = set()
    while queue:
        elapsed, state = heapq.heappop(queue)
        if state in targets:
            return elapsed
        if state not in seen:
            seen.add(state)
            for target, delay in graph[state]:
                heapq.heappush(queue, (elapsed + delay, target))
    return 0


def _recycle_lifetime(fsm):
    graph = _timed_graph(fsm, longest=True)
    exits = {state['name'] for state, action in _actions(fsm)
             if action['type'] in ('RecycleSelf', 'DestroySelf')}
    if not graph or not exits:
        return 0

    def walk(state, path):
        if state in exits:
            return 0
        if state in path:
            return -math.inf
        return max((delay + walk(target, path | {state}) for target, delay in graph[state]), default=-math.inf)

    start = fsm.get('start')
    return max(0, walk(start if start in graph else next(iter(graph)), set()))


def timed_copies(room, own, asset, pid):
    """Timed path estimate; untimed/cyclic residency still uses the normal burst/fallback pool."""
    lifetime = max((_recycle_lifetime(fsm) for _, _, fsm, _ in own), default=0)
    if not lifetime:
        return 0
    copies = 0
    for _, _, fsm, _ in room:
        targets = set()
        for state, action in _actions(fsm):
            if action['type'] in SPAWN_ACTIONS and any(
                    (target.get('asset'), target.get('go')) == (asset, pid)
                    for target in spawn_targets(fsm, action)):
                if state['name'] in targets:
                    targets.clear()
                    break
                targets.add(state['name'])
        interval = _spawn_interval(fsm, targets) if targets else 0
        if interval:
            copies += math.ceil(lifetime / interval) + 1
    return copies


def pool(visuals, templates, twins, count=COUNT, base=BASE, room=()):
    """(fsms [(owner, name, fsm, source)], object rows, spawn rows [(asset, path id, instance root)]).
    twins: spawn rows of prefabs the scene already holds (tools/psp/room_spawns.py), which are not pooled.
    room: the room's FSMs (export_room_fsms.room_fsms rows); a prefab a spawn loop makes in series gets as many copies
    as the loop can make (series_bound)."""
    from component_fields import prefab_folder
    folder = prefab_folder(visuals)
    path = folder / 'manifest.json'
    if not path.is_file():
        return [], [], []
    manifest = json.loads(path.read_text(encoding='utf-8'))
    corpse_file = folder / 'corpse-links.json'
    corpses = {}
    if corpse_file.is_file():
        import additive_levels
        bases = {level: base for level, _, base in additive_levels.levels(visuals)}
        for level, owner, asset, pid, flags, x, y, speed in json.loads(corpse_file.read_text(encoding='utf-8')):
            corpses.setdefault((asset, pid), []).extend(
                [(owner + bases.get(level, 0), flags, x, y, speed)] * (2 if flags & 1 else 1))
    # Corpses of the pooled enemies themselves, by (asset, enemy GameObject) of the prefab.
    nested_file = folder / 'nested-corpse-links.json'
    nested_corpses = {}
    if nested_file.is_file():
        for asset, owner, corpse_asset, pid, flags, x, y, speed in json.loads(nested_file.read_text(encoding='utf-8')):
            nested_corpses.setdefault((asset, owner), []).append(((corpse_asset, pid), flags, x, y, speed))
    enemy_copies = []  # (corpse prefab, (pooled enemy, flags, x, y, speed))
    twinned = {(a, p) for a, p, _ in twins}
    decoded = {}
    fsms, rows, spawns = [], [], []
    nested_spawned = set()
    direct = set()
    from component_fields import TIMED_ROOM_SPAWNS
    spawn_actions = set(SPAWN_ACTIONS) | set(TIMED_ROOM_SPAWNS)
    for _owner, _name, fsm, _source in room:
        for _state, action in _actions(fsm):
            if action['type'] not in spawn_actions:
                continue
            for target in spawn_targets(fsm, action):
                if isinstance(target.get('asset'), str) and isinstance(target.get('go'), int):
                    direct.add((target['asset'], target['go']))
    pending = list(direct | corpses.keys())
    manifest_refs = {(key.rsplit(':', 1)[0], int(key.rsplit(':', 1)[1])) for key in manifest}
    while pending:
        ref = pending.pop()
        if ref in nested_spawned or ref not in manifest_refs:
            continue
        nested_spawned.add(ref)
        asset, pid = ref
        if asset not in decoded:
            decoded[asset] = [(g, n, dict(f, states=erf.name_template_clips(f.get('states'), asset)), src)
                              for g, n, f, src in erf.room_fsms(folder, asset, templates, prefab_asset=asset)[0]]
        for _owner, _name, fsm, _source in decoded[asset]:
            for _state, action in _actions(fsm):
                if action['type'] not in spawn_actions:
                    continue
                for target in spawn_targets(fsm, action):
                    child = (target.get('asset'), target.get('go'))
                    if isinstance(child[0], str) and isinstance(child[1], int):
                        pending.append(child)
    nxt = base
    timed_budget = TIMED_POOL_BUDGET

    def place(asset, pid, tree, gos, own, look, corpse):
        nonlocal nxt
        start = len(rows)
        ids = {g: nxt + i for i, g in enumerate(gos)}
        nxt += len(gos)
        stack = []
        for n, g in zip(tree, gos):
            del stack[n['depth']:]
            parent = ids[stack[-1][0]] if stack else 0
            pose = _child_pose(folder, n['components'], stack[-1][1] if stack else None)
            stack.append((g, pose))
            col = _collider(folder, n['components'])
            has_fsm = any(x[0] == g for x in own)
            flags = POOLED | (2 if has_fsm else 0) | (1 if n['depth'] and n.get('active', True) else 0)
            if col:
                flags |= 16 | (32 if col[1] else 0)
            rows.append(dict(owner=ids[g], parent=parent, renderer=0, collider=0, x=pose[0], y=pose[1],
                             bounds=col[0] if col else [0.0] * 4, flags=flags, name=n['name'][:31],
                             source=(asset, g)))  # its GameObject in the prefab's asset file (particle emitters)
            if look and not n['depth']:
                rows[-1]['visual'] = look
                # The root's renderer as serialized (tk2d meshes are enabled; a SpriteRenderer may start off):
                # the game draws the copy only while it is on (SetSpriteRenderer / SetMeshRenderer).
                if look['enabled']:
                    rows[-1]['flags'] |= 4
        for g, name, fsm, src in own:
            fsms.append((ids[g], name, _remap(copy.deepcopy(fsm), ids, asset), src))
        if corpse is None:
            spawns.append((asset, pid, ids[gos[0]]))
        else:
            enemy, flags, x, y, speed = corpse
            rows[start]['corpse'] = (enemy, ids[gos[0]], flags, x, y, speed)
        if corpse is None:
            for g in gos:
                for prefab, flags, x, y, speed in nested_corpses.get((asset, g), ()):
                    enemy_copies.append((prefab, (ids[g], flags, x, y, speed)))
    for ref, entry in sorted(manifest.items()):
        asset, pid = ref.rsplit(':', 1)
        pid = int(pid)
        tree = entry['tree']
        # Physical objects (a Rigidbody2D on the root: projectiles, thrown items), and objects that hurt the hero drawn
        # from a converted tk2d library (False Knight Shockwave Spurt: DamageHero, no Rigidbody2D). Messages, prompts and
        # hit effects keep their native presentation code.
        root = tree[0]['components']
        look = visual(folder, asset, root)
        fade = _component(folder, root, 'SimpleSpriteFade')
        if (look and fade and fade.get('fadeInOnStart') and fade.get('recycleOnFadeIn')
                and fade['fadeInColor']['a'] == 0 and fade['fadeDuration'] > 0):
            look = dict(look, flags=look['flags'] | 128, wave_accel=-1.0 / float(fade['fadeDuration']))
        # 32768: the renderer sits on a sorting layer at or above the camera vignette's (13: False Knight Stun Effect).
        # Unity draws a higher sorting layer over everything below it, whatever the z: the PSP draws such copies
        # after the room foreground instead of among the enemies (psp/src/game_loop.cpp).
        if look:
            r = _component(folder, root, 'SpriteRenderer') or _component(folder, root, 'MeshRenderer') or {}
            if int(r.get('m_SortingLayer') or 0) >= OVER_LAYER:
                look = dict(look, flags=look['flags'] | 32768)
            # The root's Transform.localScale (Stun Effect: 3.2): a pooled copy is the prefab's instance and keeps that
            # scale until an FSM sets another (room_spawns HRPS; the copy's initial scale).
            rx, ry = root_scale(folder, root)
            if (rx, ry) != (1.0, 1.0):
                look = dict(look, root_scale=(rx, ry))
        # Without an FSM: presentation prefabs that end themselves (RecycleAfter2dtkAnimation: Slam Effect R;
        # WaveEffectControl: Death Wave Infected R; ParticleSystemAutoRecycle: Dust Hit Plume R).
        has_particle = any(n['components'].get('ParticleSystem') for n in tree)
        effect = (not root.get('PlayMakerFSM') and look and
                  (look.get('zap') or look['flags'] & (2 | 128 | 256) or look.get('bank') == 'enemy-hit-effects'))
        effect = effect or has_particle
        # DebrisParticle rocks (FK Floor rubble) when a room FSM spawns them one by one (CreateObject,
        # SpawnObjectFromGlobalPool). FlingObjectsFromGlobalPool chips stay with the game's chip effect (Geo Rock).
        if not root.get('PlayMakerFSM') and look and look['flags'] & 2048:
            effect = spawns_prefab(room, asset, pid)
        if look and look.get('bullet'):
            effect = effect or (asset, pid) in nested_spawned
        fling_copies = 0
        if look and (look.get('orb') or (asset, pid) == ('resources.assets', 7254)):
            for _owner, _name, fsm, _source in room:
                for _state, action in _actions(fsm):
                    if action['type'] not in ('FlingObjectsFromGlobalPool', 'SpawnRandomObjects'):
                        continue
                    params = action.get('params') or {}
                    if any((target.get('asset'), target.get('go')) == (asset, pid)
                           for target in spawn_targets(fsm, action)):
                        fling_copies += _int_max(fsm, params.get('spawnMax')) or 0
            effect = effect or fling_copies > 0
        # Every FSM prefab spawned by a room or nested FSM needs an instance, even when it has no renderer,
        # Rigidbody2D or DamageHero component (False Knight Stun Effect). A corpse prefab reached only through a
        # death-effect reference gets its corpse copies, not a normal pool, unless an FSM also spawns it.
        corpse_only = (asset, pid) in corpses and not spawns_prefab(room, asset, pid)
        spawned = bool(((asset, pid) in nested_spawned or spawns_prefab(room, asset, pid)) and
                       not corpse_only)
        corpse_copies = corpses.get((asset, pid), ())
        normal = (asset, pid) not in twinned and bool(effect or (root.get('PlayMakerFSM') and (
            root.get('Rigidbody2D') or (root.get('DamageHero') and look)) and
            ((asset, pid) not in corpses or spawned)) or spawned)
        if not (normal or corpse_copies):
            continue
        if asset not in decoded:
            # FileID 0 inside an asset file is that file: name its bare clip / snapshot refs (Room_Ouiji's pooled shade
            # FSM: Shade mixer snapshots 3856 / 3868), as export_room_fsms does for templates.
            decoded[asset] = [(g, n, dict(f, states=erf.name_template_clips(f.get('states'), asset)), s)
                              for g, n, f, s in erf.room_fsms(folder, asset, templates, prefab_asset=asset)[0]]
        gos = [_id(n['go']) for n in tree]
        own = [x for x in decoded[asset] if x[0] in gos]
        if not own and not effect and not corpse_copies and not spawned:
            continue
        # A copy that recycles when its Once clip ends (RecycleAfter2dtkAnimation) lives that long; a spawner may make one
        # every 60-Hz update (SpawnObjectFromGlobalPoolOverTimeV2), so the pool holds that many.
        copies = max(count, fling_copies,
                     series_bound([f for _g, _n, f, _s in room], asset, pid))
        if look and look['flags'] & 2 and look['flags'] & 16 and look['seconds'] > 0:
            copies = max(copies, math.ceil(look['seconds'] * 60 - 1e-6) + 1)
        extra = max(0, timed_copies(room, [row for row in own if row[0] == pid], asset, pid) - copies)
        if extra:
            table = Table()
            for _, _, fsm, _ in own:
                table.add_fsm(fsm)
            copy_bytes = len(table.pack()) + 256 * len(gos) + 256 * len(own)
            extra = min(extra, timed_budget // copy_bytes)
            timed_budget -= extra * copy_bytes
        instances = [None] * (copies + extra if normal else 0) + list(corpse_copies)
        for corpse in instances:
            place(asset, pid, tree, gos, own, look, corpse)
    # A pooled enemy's corpse matters when an FSM runs on it (Corpse Grub Mimic ends the Colosseum's wave).
    for (asset, pid), corpse in enemy_copies:
        entry = manifest.get(f'{asset}:{pid}')
        if not entry:
            continue
        tree = entry['tree']
        gos = [_id(n['go']) for n in tree]
        if asset not in decoded:
            decoded[asset] = [(g, n, dict(f, states=erf.name_template_clips(f.get('states'), asset)), s)
                              for g, n, f, s in erf.room_fsms(folder, asset, templates, prefab_asset=asset)[0]]
        own = [x for x in decoded[asset] if x[0] in gos]
        if own:
            place(asset, pid, tree, gos, own, visual(folder, asset, tree[0]['components']), corpse)
    return fsms, rows, spawns


def corpse_rows(rows, objects):
    owners = {row['owner'] for row in objects}
    return [row['corpse'] for row in rows if 'corpse' in row and row['corpse'][0] in owners]

