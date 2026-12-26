"""Particle emitters on room-table objects that game-run enemy FSMs toggle (HRE1 section of room-objects.bin).

PlayParticleEmitter / StopParticleEmitter / SetParticleEmission / SetParticleEmissionRate act on a child object of an
enemy (Mossman_Shaker Gas Idle / Gas Antic / Gas Attack, Moss Walker Hide / Shake Grass). Those children are rows of
the room table already, keyed by their GameObject path id in the level file, so each emitter is read here straight
from the original level (UnityPy), as tools/psp/archive_particles.py does for the Archives tank, and packed in the
same HAP1 v5 row the ambient particle runtime reads, plus what the FSM actions need: looping, playOnAwake, duration.

    python -I tools/psp/export_enemy_particles.py <levelN> <owner> ...   (prints what it would export)

Record: u32 owner, u16 texture, u16 flags, u8 shape, u8 bursts, u8 prewarm,
u8 trigger (0 normal, 1 death with freeze, 2 death without freeze, 3 uninfected hit, 4 ghost hit),
f32 duration, u32 pool contribution, then sampled particle data.
"""
import math
import os
from functools import lru_cache
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))



def environment():
    import ability_source as A
    sys.path.insert(0, str(A.SOURCE / '_private/tools/boss-python'))
    import UnityPy
    from watcher_unity import AlignedGenerator
    from managed_dlls import load_managed
    # The checkout's own game copy first: player builds have no source root beside the checkout, and reading
    # from it failed every enemy particle, tk2d and prefab export there (2026-12-10).
    src = ROOT / '_private/original/Hollow Knight/hollow_knight_Data'
    if not (src / 'Managed').is_dir():
        src = A.SOURCE / '_private/original/Hollow Knight/hollow_knight_Data'
    env = UnityPy.Environment(path=str(src))
    g = AlignedGenerator('6000.0.61f1')
    load_managed(g, str(src / 'Managed'))
    env.typetree_generator = g
    return env, src


def _load_level(level):
    env, src = environment()
    env.load_file(str(src / level))
    return env, src


def _tree(reader):
    return reader.read_typetree()


if os.environ.get('HKPSP_FAST_CHECKPOINT') == '1':
    _trees = {}
    _scripts = {}
    _field_names = {}

    def script_ref(reader):
        key = id(reader)
        if key not in _scripts:
            script = reader.parse_monobehaviour_head().m_Script
            _scripts[key] = (reader, dict(m_FileID=script.m_FileID, m_PathID=script.m_PathID))
        return _scripts[key][1]

    def fields(reader, required):
        key = id(reader)
        if key not in _field_names:
            node = reader._get_typetree_node()
            _field_names[key] = (reader, {child.m_Name for child in node.m_Children})
        return tree(reader) if required in _field_names[key][1] else {}

    def tree(reader):
        key = id(reader)
        if key not in _trees:
            _trees[key] = (reader, reader.read_typetree())
        return _trees[key][1]

    @lru_cache(maxsize=1)
    def _shared_environment():
        return environment()

    @lru_cache(maxsize=1)
    def room_level(level):
        _trees.clear()
        _scripts.clear()
        _field_names.clear()
        env, src = _shared_environment()
        for mapping in (env.files, env.cabs):
            for key, asset in list(mapping.items()):
                if getattr(asset, 'name', '').startswith('level'):
                    del mapping[key]
        env.load_file(str(src / level))
        return env, src
else:
    tree = _tree
    room_level = _load_level

    def script_ref(reader):
        return tree(reader).get('m_Script') or {}

    def fields(reader, required):
        return tree(reader)


def emitters(level, owners):
    """[(owner, system typetree, transform typetree, renderer typetree, material ref)] for owners with a ParticleSystem.
    An owner may be (asset-local path id, table owner) for pooled or additive copies."""
    env, src = room_level(level)
    f = next(x for x in env.files.values() if getattr(x, 'name', '') == level)
    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        parts = {}
        for c in tree(go)['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if o and o.type.name in ('Transform', 'ParticleSystem', 'ParticleSystemRenderer'):
                parts[o.type.name] = o
        if 'ParticleSystem' not in parts or 'ParticleSystemRenderer' not in parts:
            continue
        parts = {kind: tree(reader) for kind, reader in parts.items()}
        mats = [m for m in parts['ParticleSystemRenderer'].get('m_Materials', []) if m['m_PathID']]
        material = None
        if mats:
            m = mats[0]
            material = (f.externals[m['m_FileID'] - 1].path.split('/')[-1] if m['m_FileID'] else level, m['m_PathID'])
        out.append((owner, parts['ParticleSystem'], parts['Transform'], parts['ParticleSystemRenderer'], material))
    return out


def summary(system):
    init, emission = system['InitialModule'], system['EmissionModule']
    on = [k for k, v in system.items() if isinstance(v, dict) and v.get('enabled')]
    return dict(looping=bool(system.get('looping')), awake=bool(system.get('playOnAwake')),
                duration=float(system.get('lengthInSec', 0)), max=int(init['maxNumParticles']),
                life=init['startLifetime'].get('scalar'), rate=emission['rateOverTime'].get('scalar'),
                bursts=int(emission.get('m_BurstCount', 0)), shape=system['ShapeModule'].get('type'), modules=on)


# Record: HEAD, then FLOATS fixed floats, then SAMPLES colour (rgba) and SAMPLES size samples over the lifetime.
# flags: 1 looping, 2 playOnAwake, 4 world simulation space, 8 emission on, 16 colour over life, 32 size over life,
# 64 force, 128 clamp velocity, 256 rotation over life, 512 rotation by speed, 1024 velocity over life.
HEAD = struct.Struct('<IHHBBBxfI')
FLOATS = 52
SAMPLES = 16
DEG = 57.29577951308232


def pack(owner, system, transform, texture, tint=(1.0, 1.0, 1.0, 1.0)):
    """One HRE1 record and the live particle count the emitter can need. tint: the material colour every particle is
    multiplied by (material_tint), folded into the start colour."""
    from archive_particles import samples, gradient_samples
    from convert_ambient_particles import _gradient_samples, _minmax_samples, _range
    def rng(curve):
        lo, hi = samples(curve, _range)
        return (min(lo, hi), max(lo, hi))
    def on(name):
        return bool((system.get(name) or {}).get('enabled'))
    init, emission, shape = system['InitialModule'], system['EmissionModule'], system['ShapeModule']
    looping, awake = bool(system.get('looping')), bool(system.get('playOnAwake'))
    duration = float(system.get('lengthInSec', 0))
    flags = (1 if looping else 0) | (2 if awake else 0) | (4 if int(system.get('moveWithTransform', 0)) == 1 else 0)
    flags |= (8 if emission.get('enabled') else 0) | (16 if on('ColorModule') else 0) | (32 if on('SizeModule') else 0)
    flags |= (64 if on('ForceModule') else 0) | (128 if on('ClampVelocityModule') else 0)
    flags |= (256 if on('RotationModule') else 0) | (512 if on('RotationBySpeedModule') else 0)
    flags |= (1024 if on('VelocityModule') else 0)
    rate, life = rng(emission['rateOverTime']), rng(init['startLifetime'])
    bursts = []
    for b in (emission.get('m_Bursts') or [])[:2]:
        bursts.append((float(b.get('time', 0)), rng(b['countCurve'])[1] if 'countCurve' in b else float(b.get('maxCount', 0))))
    start = init['startColor']
    cmax = [float(start['maxColor'][c]) for c in 'rgba']
    cmin = [float(start['minColor'][c]) for c in 'rgba'] if start.get('minMaxState') == 2 else cmax
    cmax = [v * t for v, t in zip(cmax, tint)]; cmin = [v * t for v, t in zip(cmin, tint)]
    lp = transform['m_LocalPosition']
    scale = shape.get('m_Scale') or {'x': 1, 'y': 1, 'z': 1}
    vel = system.get('VelocityModule') or {}
    force = system.get('ForceModule') or {}
    clamp = system.get('ClampVelocityModule') or {}
    rot = system.get('RotationModule') or {}
    rbs = system.get('RotationBySpeedModule') or {}
    zero = (0.0, 0.0)
    floats = [*rate, *life, *rng(init['startSpeed']), *rng(init['startSize']),
              *(v * DEG for v in rng(init['startRotation'])), *rng(init['gravityModifier']), *cmin, *cmax,
              float((shape.get('radius') or {}).get('value', shape.get('radius', 0)) if isinstance(shape.get('radius'), dict) else shape.get('radius', 0)),
              float(shape.get('angle', 0)), abs(float(scale['x'])) * .5, abs(float(scale['y'])) * .5,
              float(lp['x']), float(lp['y']),
              *(rng(vel['x']) if on('VelocityModule') else zero), *(rng(vel['y']) if on('VelocityModule') else zero),
              *(rng(force['x']) if on('ForceModule') else zero), *(rng(force['y']) if on('ForceModule') else zero),
              rng(clamp['magnitude'])[1] if on('ClampVelocityModule') else 0.0, float(clamp.get('dampen', 0)),
              *((v * DEG for v in rng(rot['curve'])) if on('RotationModule') else zero),
              *((v * DEG for v in rng(rbs['curve'])) if on('RotationBySpeedModule') else zero),
              *((float(rbs['range']['x']), float(rbs['range']['y'])) if on('RotationBySpeedModule') else zero),
              *(v for b in bursts + [(0.0, 0.0)] * (2 - len(bursts)) for v in b)]
    floats += [0.0] * (FLOATS - len(floats))
    assert len(floats) == FLOATS, len(floats)
    # Texture Sheet Animation over the whole sheet (Crossroads BG_swarm / FG_swarm: 4 x 1 wing frames, 27 cycles per
    # lifetime). Without it every particle draws all tiles at once (black comb stripes). f[46] = cycles, f[47] / f[48]
    # tiles; the runtime steps through all tilesX x tilesY frames, row by row. blood_records sets its own sheet mode.
    uv = system.get('UVModule') or {}
    if uv.get('enabled') and int(uv.get('animationType', 0)) == 0:
        fot = uv['frameOverTime']
        keys = [(float(k['time']), float(k['value'])) for k in (fot.get('maxCurve') or {}).get('m_Curve', [])]
        linear = int(fot.get('minMaxState', 0)) == 1 and keys == [(0.0, 0.0), (1.0, 1.0)]
        if int(uv.get('timeMode', 0)) != 0 or int(uv.get('mode', 0)) != 0 or not linear:
            raise ValueError(f'owner {owner}: texture sheet mode {uv.get("mode")} time {uv.get("timeMode")} curve {keys} not ported')
        flags |= SHEET
        floats[46], floats[47], floats[48] = max(1.0, float(uv.get('cycles', 1))), float(uv['tilesX']), float(uv['tilesY'])
    elif uv.get('enabled'):
        # Single Row with Random Row (rock / glass / dust variants, 1 x 3..6): each particle keeps one random row and steps
        # through that row's tilesX frames over its lifetime, as the blood records do (f[46] stays 0). Other row modes
        # are refused so they cannot be dropped silently.
        if int(uv.get('rowMode', 1)) != 1 or int(uv.get('mode', 0)) != 0:
            raise ValueError(f'owner {owner}: texture sheet row mode {uv.get("rowMode")} mode {uv.get("mode")} not ported')
        flags |= SHEET
        floats[47], floats[48] = float(uv['tilesX']), float(uv['tilesY'])
    colors = (gradient_samples(system['ColorModule']['gradient']['maxGradient'], _gradient_samples)
              if on('ColorModule') else [(1.0, 1.0, 1.0, 1.0)] * SAMPLES)
    sizes = samples(system['SizeModule']['curve'], _minmax_samples) if on('SizeModule') else [1.0] * SAMPLES
    # Live particles: a looping emitter keeps rate x longest life; a one-shot emits for its duration (+ bursts).
    emitted = rate[1] * (life[1] if looping else min(duration, life[1]) if duration > 0 else 0)
    need = min(int(init['maxNumParticles']), math.ceil(emitted + sum(c for _, c in bursts)) + 1)
    rec = HEAD.pack(owner, texture, flags, int(shape.get('type', 0)), len(bursts),
                    bool(system.get('prewarm')), duration, need)
    rec += struct.pack(f'<{FLOATS}f', *floats)
    rec += struct.pack(f'<{SAMPLES * 4}f', *(v for c in colors for v in c))
    rec += struct.pack(f'<{SAMPLES}f', *sizes)
    return rec, need


# SpawnBlood (GlobalPrefabDefaults resources.assets 26104 .bloodSplatterParticle): the blood splatter 7991 and its
# collision sub-emitter splash 8309, run by include/enemy_particles.hpp blood() as owners BLOOD and SPLASH.
# New flags: 2048 arc circle (SpawnBlood's arc), 4096 texture sheet (random row, frames over the lifetime; f[47] tilesX,
# f[48] tilesY), 8192 stretched billboard (f[49] velocity scale, length scale 1), 16384 killed by the terrain,
# 32768 collision sub-emitter (f[50] its record index). f[51] > 0: particle size scale (Local scaling mode).
BLOOD, SPLASH = 0x7ff00010, 0x7ff00011
ARC, SHEET, STRETCH, KILL, SUB = 2048, 4096, 8192, 16384, 32768
# Pools: Unity spawns one pooled blood instance per call (up to max x 1.3 each, life 4-5 s) and each has its own splash
# (max 35); the room keeps one shared pool for each, a full pool skips particles.
BLOOD_POOL, SPLASH_POOL = 512, 128


def blood_records(mats, sizes, first):
    """([record bytes], live particles): the blood and splash records at indices first and first + 1; mats and sizes get
    their textures."""
    from archive_particles import samples
    from convert_ambient_particles import _range
    env, src = environment()
    env.load_file(str(src / 'resources.assets'))
    f = next(x for x in env.files.values() if getattr(x, 'name', '') == 'resources.assets')
    gpd = f.objects[26104].read_typetree()
    # include/room_fsms.hpp SpawnBlood multiplies by these constants.
    assert abs(gpd['amountMultiplier'] - 1.3) < 1e-6 and abs(gpd['speedMultiplier'] - 1.2) < 1e-6, gpd
    found = {o: (s, t, r, m) for o, s, t, r, m in emitters('resources.assets', [7991, 8309])}
    recs = []
    for src_owner, owner, pool in ((7991, BLOOD, BLOOD_POOL), (8309, SPLASH, SPLASH_POOL)):
        system, transform, renderer, material = found[src_owner]
        if material not in mats:
            mats.append(material); sizes.append(0.0)
        i = mats.index(material)
        rec, _need = pack(owner, system, transform, i)
        head = list(HEAD.unpack_from(rec, 0))
        fl = list(struct.unpack_from(f'<{FLOATS}f', rec, HEAD.size))
        scale = abs(float(transform['m_LocalScale']['x']))
        flags = head[2] & ~(1 | 2 | 8)  # started only by SpawnBlood or a collision, never on room entry
        fl[24] = fl[25] = 0.0  # the prefab's saved position: SpawnBlood places it
        uv = system['UVModule']
        if uv.get('enabled'):
            assert uv['animationType'] == 1 and uv['rowMode'] == 1, uv  # single row, random row
            flags |= SHEET; fl[47], fl[48] = float(uv['tilesX']), float(uv['tilesY'])
        mode = int(system.get('scalingMode', 1))
        if mode == 2:
            fl[20] *= scale  # Shape scaling: the transform scales the emission shape only
        elif mode == 1:
            fl[51] = scale  # Local scaling: the transform scales the particles
        if int(renderer.get('m_RenderMode', 0)) == 1:
            assert abs(float(renderer.get('m_LengthScale', 1)) - 1) < 1e-6, renderer.get('m_LengthScale')
            flags |= STRETCH; fl[49] = float(renderer['m_VelocityScale'])
        if int(system['ShapeModule'].get('type', 0)) == 10:
            flags |= ARC
        coll = system.get('CollisionModule') or {}
        if coll.get('enabled'):
            # 2D world collision with the terrain layer (256); all life is lost on contact.
            assert coll['type'] == 1 and coll['collidesWith']['m_Bits'] == 256 and \
                coll['m_EnergyLossOnCollision']['scalar'] == 1, coll
            flags |= KILL
        if owner == BLOOD:
            assert [e.get('type') for e in system['SubModule']['subEmitters']] == [1]  # one Collision sub-emitter
            flags |= SUB; fl[50] = float(first + 1)
        head[0], head[2], head[5], head[7] = owner, flags, False, pool
        recs.append(HEAD.pack(*head) + struct.pack(f'<{FLOATS}f', *fl) + rec[HEAD.size + 4 * FLOATS:])
        sizes[i] = max(sizes[i], max(samples(system['InitialModule']['startSize'], _range)) * max(1.0, fl[51]))
    return recs, BLOOD_POOL + SPLASH_POOL


def textures(mats):
    """RGBA images of each material's _MainTex, in texture index order (appended to the room atlas as sprites, as
    tools/psp/transcode_room.py does for the Archives particles)."""
    env, src = environment()
    out = []
    for asset, pid in mats:
        env.load_file(str(src / asset))
        a = next(x for x in env.files.values() if getattr(x, 'name', '') == asset)
        m = a.objects[pid].read_typetree()
        tex = dict(m['m_SavedProperties']['m_TexEnvs'])['_MainTex']['m_Texture']
        if tex['m_FileID']:
            name = a.externals[tex['m_FileID'] - 1].path.split('/')[-1]
            env.load_file(str(src / name)); a = next(x for x in env.files.values() if getattr(x, 'name', '') == name)
        out.append(a.objects[tex['m_PathID']].read().image.convert('RGBA'))
    return out


_TINTS = {}


def material_tint(material):
    """The colour the material multiplies each particle by, from its shader source: Sprites/* (Sprites/Lit, the FK
    Destroy Dust's Particle_Lift_Dust) _Color x _RendererColor; the legacy Particles/* shaders 2 x _TintColor (grey 0.5
    leaves the particle as it is); any other shader 1. Scene lighting is not baked in: the runtime grades the room."""
    if material in _TINTS:
        return _TINTS[material]
    env, src = environment()
    asset, pid = material
    env.load_file(str(src / asset))
    a = next(x for x in env.files.values() if getattr(x, 'name', '') == asset)
    m = a.objects[pid].read_typetree()
    sh, name = m['m_Shader'], ''
    holder = a
    if sh['m_FileID']:
        ext = a.externals[sh['m_FileID'] - 1].path.split('/')[-1]
        if (src / ext).is_file():
            env.load_file(str(src / ext)); holder = next(x for x in env.files.values() if getattr(x, 'name', '') == ext)
        else:
            holder = None
    if holder is not None and sh['m_PathID'] in holder.objects:
        so = holder.objects[sh['m_PathID']].read_typetree()
        name = (so.get('m_ParsedForm') or {}).get('m_Name') or so.get('m_Name') or ''
    colors = dict(m['m_SavedProperties']['m_Colors'])
    rgba = lambda c: tuple(float(c[k]) for k in 'rgba')
    if name.startswith('Sprites/'):
        c, r = rgba(colors.get('_Color', {'r': 1, 'g': 1, 'b': 1, 'a': 1})), rgba(colors.get('_RendererColor', {'r': 1, 'g': 1, 'b': 1, 'a': 1}))
        out = tuple(x * y for x, y in zip(c, r))
    elif name.startswith('Particles/') and '_TintColor' in colors:
        out = tuple(min(2.0, 2 * v) for v in rgba(colors['_TintColor']))
    else:
        out = (1.0, 1.0, 1.0, 1.0)
    _TINTS[material] = out
    return out


def section(level, owners):
    """(HRE1 bytes, [(asset, material path id)] in texture index order, total live particles)."""
    data, mats, total, _sizes = section_sizes(level, owners)
    return data, mats, total


def _effect_prefabs(level, hit):
    """Resolve placed effect owners, prefab references, origins and trigger modes."""
    env, _ = room_level(level)
    asset = next(file for file in env.files.values() if getattr(file, 'name', '') == level)
    scripts, out = {}, {}
    for component in asset.objects.values():
        if component.type.name != 'MonoBehaviour':
            continue
        head = component.parse_monobehaviour_head()
        script = head.m_Script
        key = (script.m_FileID, script.path_id)
        if not script.path_id:
            continue
        if key not in scripts:
            scripts[key] = script.deref().read().m_ClassName
        variant = scripts[key]
        fields = ({'EnemyHitEffectsUninfected': 'uninfectedHitPt', 'EnemyHitEffectsGhost': 'ghostHitPt'} if hit else
                  {'EnemyDeathEffectsBubble': 'bubblePopPrefab', 'EnemyDeathEffectsUninfected': 'uninfectedDeathPt'})
        field = fields.get(variant)
        if not field:
            continue
        data = tree(component)
        prefab = data[field]
        if data.get('m_Enabled', 1) and prefab['m_PathID']:
            file_id = prefab['m_FileID']
            name = asset.externals[file_id - 1].path.split('/')[-1] if file_id else level
            origin = data['effectOrigin']
            mode = (3 if variant == 'EnemyHitEffectsUninfected' else 4) if hit else (
                variant == 'EnemyDeathEffectsBubble' or bool(data['doKillFreeze']))
            out[head.m_GameObject.path_id] = ((name, prefab['m_PathID']), (origin['x'], origin['y']), mode)
    return out


def death_prefabs(level):
    return _effect_prefabs(level, False)


def hit_prefabs(level):
    return _effect_prefabs(level, True)


def section_sizes(level, owners, blood=False, joined=(), pooled=(), *, manual=None, deaths=None, hits=None):
    """section() plus the largest start size each texture is drawn at (the bank's page density). joined: additive
    levels [(level, local owners, base)] whose emitters follow, their owners moved by base (tools/psp/additive_levels.py).
    pooled: pooled prefab copies [(asset file, [(path id, table owner)])] (tools/psp/room_prefab_pool.py), read from the
    prefab's asset file."""
    from archive_particles import samples
    from convert_ambient_particles import _range
    found = emitters(level, owners) if owners else []
    for lvl, own, base in joined:
        found += [(o + base, s, t, r, m) for o, s, t, r, m in emitters(lvl, own)]
    for asset, pairs in pooled:
        found += emitters(asset, pairs)
    mats, recs, total, sizes = [], [], 0, []
    for owner, system, transform, renderer, material in found:
        if material not in mats:
            mats.append(material); sizes.append(0.0)
        i = mats.index(material)
        rec, need = pack(owner, system, transform, i, material_tint(material))
        if manual and owner in manual:
            need = min(int(system['InitialModule']['maxNumParticles']), need + manual[owner])
            rec = rec[:16] + struct.pack('<I', need) + rec[20:]
        recs.append(rec); total += need
        sizes[i] = max(sizes[i], max(samples(system['InitialModule']['startSize'], _range)))
    prefabs = {}
    effects = [(owner, ref, origin, 1 if freeze else 2) for owner, (ref, origin, freeze) in (deaths or {}).items()]
    effects += [(owner, ref, origin, mode) for owner, (ref, origin, mode) in (hits or {}).items()]
    for owner, ref, origin, mode in sorted(effects):
        key = (ref, mode >= 3)
        if key not in prefabs:
            [(unused, system, transform, renderer, material)] = emitters(ref[0], [ref[1]])
            if system.get('looping') or renderer['m_RenderMode'] != 0 or system['ShapeModule']['type'] != 10:
                raise ValueError(f'Unsupported enemy effect particle configuration: {ref}')
            if material not in mats:
                mats.append(material); sizes.append(0.0)
            index = mats.index(material)
            sizes[index] = max(sizes[index], max(samples(system['InitialModule']['startSize'], _range)))
            zero_origin = dict(transform, m_LocalPosition={'x': 0, 'y': 0})
            rec, need = pack(0, dict(system, playOnAwake=False), zero_origin, index)
            if mode >= 3:
                arc = system['ShapeModule']['arc']
                if arc['mode'] != 0:
                    raise ValueError(f'Unsupported enemy hit particle arc: {ref}')
                offset = HEAD.size + 21 * 4
                rec = rec[:offset] + struct.pack('<f', arc['value']) + rec[offset + 4:]
            prefabs[key] = rec, need
        rec, need = prefabs[key]
        offset = HEAD.size + 24 * 4
        recs.append(struct.pack('<I', owner) + rec[4:11] + bytes((mode,)) + rec[12:offset]
                    + struct.pack('<2f', *origin) + rec[offset + 8:])
        total += need
    if blood:  # the room's FSMs run SpawnBlood
        more, live = blood_records(mats, sizes, len(recs))
        recs += more; total += live
    return b'HRE1' + struct.pack('<I', len(recs)) + b''.join(recs), mats, total, sizes



BANK = 'enemy-particles'


def bank_files(mats, sizes, work):
    """{file name: bytes} of the room's particle texture bank: enemy-particles.bin and enemy-particles-page-N.hpt,
    the names the PSP loads next to the room tables (psp/src/actors.cpp EnemyParticleArt)."""
    import shutil
    work = Path(work)
    shutil.rmtree(work, ignore_errors=True)
    bank(textures(mats), sizes, work, BANK)
    out = {BANK + '.bin': (work / (BANK + '.psp.bin')).read_bytes()}
    for page in sorted(work.glob('page-*.hpt')):
        out[BANK + '-' + page.name] = page.read_bytes()
    shutil.rmtree(work, ignore_errors=True)
    return out


def write_bank(dst, files):
    """Replace the room's particle bank in dst with files ({} removes a stale one)."""
    dst = Path(dst)
    for old in dst.glob(BANK + '*'):
        if old.name not in files:
            old.unlink()
    for name, data in files.items():
        (dst / name).write_bytes(data)


if __name__ == '__main__' and len(sys.argv) > 2 and sys.argv[1] == '--pack':
    data, mats, total = section(sys.argv[2], [int(x) for x in sys.argv[3:]])
    print('HRE1', len(data), 'bytes', (len(data) - 8) // (HEAD.size + 4 * (FLOATS + SAMPLES * 5)) , 'records', 'textures', mats, 'live', total)
    sys.exit(0)

if __name__ == '__main__':
    level, owners = sys.argv[1], [int(x) for x in sys.argv[2:]]
    for owner, system, transform, renderer, material in emitters(level, owners):
        s = summary(system)
        # Live particles an emitter can hold: rate x longest life, capped by maxNumParticles.
        need = min(s['max'], math.ceil((s['rate'] or 0) * (s['life'] or 0)) + 1)
        print(owner, material, s, 'live', need)


def bank(images, max_sizes, out, stem):
    """PSA1 table + pages for the room's particle textures: sprite i = texture i, a unit quad (-.5..+.5), one clip
    'tex<i>' each, written as out/<stem>.psp.bin and out/page-N.hpt like the scene-enemy banks
    (transcode_anim_libraries.emit_bank). max_sizes: the largest world size a texture is drawn at, for its density."""
    import transcode_room as room
    Image = room.import_pil()
    ppu = room.room_focal_length(480, 272) / 38.1
    out = Path(out); out.mkdir(parents=True, exist_ok=True)
    for stale in out.glob('page-*'):
        stale.unlink()
    staging = out / 'source'; staging.mkdir(exist_ok=True)
    places, count = room.pack([im.size for im in images], page=2048)
    pages = [Image.new('RGBA', (2048, 2048)) for _ in range(count)]
    records, factors = [], []
    for i, (im, (page, x, y)) in enumerate(zip(images, places)):
        room.paste_padded(pages[page], im, x, y)
        records.append((page, x, y, im.width, im.height, -.5, -.5, .5, .5))
        world = max(1e-3, float(max_sizes[i]))
        # Texels the largest particle covers on screen, capped at 256 on the long side (about the PSP screen height,
        # 272): a large source (Crossroads_04 210 x 550) would not fit a 512 page and would fail the room's regen.
        k = min(1., world * ppu / max(im.width, im.height), 256. / max(im.width, im.height))
        factors.append((k, k))
    for n, im in enumerate(pages):
        im.save(staging / f'page-{n}.png')
    sizes, page_count, stats, sprite_bytes = room.build_pages(Image, staging, 'page-{n}.png', count, records, factors, out)
    clips = b''.join(struct.pack('<48sf4I', f'tex{i}'.encode(), 1.0, 0, 0, i, 1) for i in range(len(images)))
    frames = struct.pack(f'<{len(images)}I', *range(len(images)))
    psp = (b'PSA1' + struct.pack('<6I', 1, 512, page_count, len(images), len(images), len(images)) +
           sprite_bytes + clips + frames)  # no frame events: the AEV1 tail is empty (animation_library.event_bytes)
    (out / f'{stem}.psp.bin').write_bytes(psp)
    return dict(pages=page_count, sprites=len(images), bytes=len(psp), page_stats=stats)
