"""Room object components and tags the room FSMs ask about: the 'HRC1' section of room-objects.bin.

HasComponent (BoxCollider2D on breakables, RestBenchTilt on benches, DontClinkGates), BoxColliderOffset (the
breakables' hit effects) and GetTag (Shiny Control: 'Extra Tag' grub, 'Boss' bubble) read these per object, so each
table object is read here straight from the original level (UnityPy, as tools/psp/export_enemy_particles.py does).

  'HRC1', u32 k, then k records of u32 owner, u16 tag (GameObject.m_Tag: 0 Untagged, 1..7 built-in, 20000 + i the
  TagManager's i-th tag), u8 flags (1 BoxCollider2D, 2 RestBenchTilt, 4 DontClinkGates), u8 pad,
  f32 offset x, f32 offset y (the first BoxCollider2D's m_Offset, as GetComponent<BoxCollider2D>() returns it)

Only objects with a tag other than Untagged or a flag get a record. Usage (prints what it would export):
    python -I tools/psp/export_room_components.py <levelN> <owner> ...
"""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))

RECORD = struct.Struct('<IHBxff')
SCRIPTS = {'RestBenchTilt': 2, 'DontClinkGates': 4}


def _vec(v):
    return float(v.get('x', v.get('m_X', 0.0))), float(v.get('y', v.get('m_Y', 0.0)))


def records(level, owners):
    """[(owner, tag, flags, offset x, offset y)] for the owners that carry a tag or a flagged component."""
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    names = {}

    def script_name(mono):
        ref = eep.script_ref(mono)
        fid, pid = int(ref.get('m_FileID', 0)), int(ref.get('m_PathID', 0))
        if not pid:
            return ''
        host = f if fid == 0 else None
        if host is None:
            ext = f.externals[fid - 1].path.split('/')[-1]
            if ext not in files:
                env.load_file(str(src / ext))
                files.update({getattr(x, 'name', ''): x for x in env.files.values()})
            host = files.get(ext)
        key = (id(host), pid)
        if key not in names:
            o = host.objects.get(pid) if host else None
            names[key] = (eep.tree(o).get('m_ClassName', '') if o else '')
        return names[key]

    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)  # pooled copies: (path id, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        t = eep.tree(go)
        tag, flags, ox, oy = int(t.get('m_Tag', 0)), 0, 0.0, 0.0
        for c in t['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if not o:
                continue
            kind = o.type.name
            if kind == 'BoxCollider2D' and not flags & 1:
                flags |= 1
                ox, oy = _vec(eep.tree(o).get('m_Offset') or {})
            elif kind == 'MonoBehaviour':
                flags |= SCRIPTS.get(script_name(o), 0)
        if tag or flags:
            out.append((owner, tag, flags, ox, oy))
    return out


def section(level, owners):
    """The packed HRC1 section, or b'' when no owner has a record."""
    recs = records(level, owners)
    if not recs:
        return b''
    return b'HRC1' + struct.pack('<I', len(recs)) + b''.join(RECORD.pack(*r) for r in recs)


# 'HRG1', u32 k, then k records of u32 owner, f32 Rigidbody2D gravityScale, u8 bodyType (0 dynamic, 1 kinematic,
# 2 static), u8 flags (1 ObjectBounce, 2 its sendFSMEvent), u16 pad, f32 bounceFactor, f32 speedThreshold: the fall
# and bounce of flung objects (FlingObject: shinies, Hit Around, Hurl). Only owners with a Rigidbody2D get a record.
FALL = struct.Struct('<IfBBxxff')


def fall_records(level, owners):
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)  # pooled copies: (path id, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        body, bounce = None, None
        for c in eep.tree(go)['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if not o:
                continue
            if o.type.name == 'Rigidbody2D' and body is None:
                body = eep.tree(o)
            elif o.type.name == 'MonoBehaviour':
                t = eep.fields(o, 'bounceFactor')
                if 'bounceFactor' in t and 'speedThreshold' in t:
                    bounce = t
        if body is None:
            continue
        flags = (1 if bounce else 0) | (2 if bounce and bounce.get('sendFSMEvent') else 0)
        out.append((owner, float(body.get('m_GravityScale', 1.0)), int(body.get('m_BodyType', 0)), flags,
                    float(bounce.get('bounceFactor', 0.0)) if bounce else 0.0,
                    float(bounce.get('speedThreshold', 1.0)) if bounce else 1.0))
    return out


def fall_section(level, owners):
    recs = fall_records(level, owners)
    if not recs:
        return b''
    return b'HRG1' + struct.pack('<I', len(recs)) + b''.join(FALL.pack(*r) for r in recs)


if __name__ == '__main__':
    lvl, own = sys.argv[1], [int(x) for x in sys.argv[2:]]
    for r in records(lvl, own):
        print(r)
    for r in fall_records(lvl, own):
        print('fall', r)

# 'HRR1', u32 k, then k records of u32 owner, f32 recoilSpeedBase, f32 recoilDuration, u8 flags (1 freezeInPlace,
# 2 preventRecoilUp), u8 x3 pad: the Recoil component BeginRecoil drives (Recoil.RecoilByDirection, decompiled in
# build/psp/enemy-bridge-decomp.txt). Only owners with a Recoil MonoBehaviour get a record.
RECOIL = struct.Struct('<IffBxxx')


def recoil_records(level, owners):
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)  # pooled copies: (path id, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        for c in eep.tree(go)['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if not o or o.type.name != 'MonoBehaviour':
                continue
            t = eep.fields(o, 'recoilSpeedBase')
            if 'recoilSpeedBase' in t and 'recoilDuration' in t and 'freezeInPlace' in t:
                out.append((owner, float(t['recoilSpeedBase']), float(t['recoilDuration']),
                            (1 if t.get('freezeInPlace') else 0) | (2 if t.get('preventRecoilUp') else 0)))
                break
    return out


def recoil_section(level, owners):
    recs = recoil_records(level, owners)
    if not recs:
        return b''
    return b'HRR1' + struct.pack('<I', len(recs)) + b''.join(RECOIL.pack(*r) for r in recs)


# 'HRA1', u32 k, then k clips: u32 owner, char state[32] (NUL padded), f32 length, u32 curves, then per curve u32 target
# owner, u8 kind (0 position x, 1 position y, 2 position z, 3 GameObject active), u8 x3 pad, u32 segments, then per
# segment f32 time, f32 a, b, c, d (value = ((a*dt + b)*dt + c)*dt + d, dt = time into the segment).
# The Mecanim clips of the Animators on table objects (AnimatorController, not override controllers), read from the
# streamed clip data of their muscle clip: what AnimatorPlay plays (Ruins2_11_b Love Door Open). The state a clip
# belongs to is the controller state whose name ends the clip name, or the controller's only clip [H].
ANIM_HEAD = struct.Struct('<I32sfI')
ANIM_CURVE = struct.Struct('<IBxxxI')
ANIM_SEGMENT = struct.Struct('<5f')


def _streamed(words):
    """Streamed clip frames: [(time, [(curve index, a, b, c, d)])]."""
    b = struct.pack(f'<{len(words)}I', *words)
    o, frames = 0, []
    while o + 8 <= len(b):
        t, n = struct.unpack_from('<fI', b, o); o += 8
        keys = []
        for _ in range(n):
            keys.append(struct.unpack_from('<i4f', b, o)); o += 20
        frames.append((t, keys))
    return frames


def anim_records(level, owners):
    import zlib
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    table = set(owners)

    def host(h, ref):
        if not ref or not ref.get('m_PathID'):
            return None, None
        if ref['m_FileID'] == 0:
            return h, h.objects.get(ref['m_PathID'])
        ext = h.externals[ref['m_FileID'] - 1].path.split('/')[-1]
        if ext not in files:
            env.load_file(str(src / ext))
            files.update({getattr(x, 'name', ''): x for x in env.files.values()})
        hh = files.get(ext)
        return hh, (hh.objects.get(ref['m_PathID']) if hh else None)

    def descendants(go_id):
        """{crc32 of the path below go_id: object path id} (AnimationClip binding paths)."""
        out = {}
        go = eep.tree(f.objects[go_id])
        tr = next((f.objects[c['component']['m_PathID']] for c in go['m_Component']
                   if f.objects.get(c['component']['m_PathID']) and f.objects[c['component']['m_PathID']].type.name == 'Transform'), None)
        stack = [(tr, '')] if tr else []
        while stack:
            t, path = stack.pop()
            for ch in eep.tree(t).get('m_Children', []):
                co = f.objects.get(ch['m_PathID'])
                if not co:
                    continue
                cgo = eep.tree(co)['m_GameObject']['m_PathID']
                name = eep.tree(f.objects[cgo])['m_Name']
                p = name if not path else path + '/' + name
                out[zlib.crc32(p.encode('utf-8'))] = cgo
                stack.append((co, p))
        return out

    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)  # pooled copies: (path id, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        animator = None
        for c in eep.tree(go)['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if o and o.type.name == 'Animator':
                animator = eep.tree(o); break
        if not animator:
            continue
        h, ctrl = host(f, animator['m_Controller'])
        if not ctrl or ctrl.type.name != 'AnimatorController':
            continue
        ct = eep.tree(ctrl)
        states = sorted({v for _, v in (ct.get('m_TOS') or []) if v and '.' not in v and '->' not in v and v not in ('Base Layer', 'GravityWeight')})
        clips = ct.get('m_AnimationClips') or []
        kids = None
        for ref in clips:
            ch, co = host(h, ref)
            if not co:
                continue
            clip = eep.tree(co)
            name = clip.get('m_Name', '')
            match = [s for s in states if name.endswith(s)]
            state = max(match, key=len) if match else (name if len(clips) == 1 else None)
            if not state:
                continue
            mc = clip['m_MuscleClip']; data = mc['m_Clip']['data']
            if data['m_DenseClip']['m_CurveCount'] or data['m_ConstantClip']['data']:
                continue  # only streamed clips are read
            # curve index -> (target, kind) from the generic bindings, in order.
            targets = []
            for bnd in clip['m_ClipBindingConstant']['genericBindings']:
                if bnd['path'] == 0:
                    target = owner
                else:
                    if kids is None:
                        kids = descendants(owner)
                    target = kids.get(bnd['path'], 0)
                if bnd['typeID'] == 4 and bnd['attribute'] == 1:
                    targets += [(target, 0), (target, 1), (target, 2)]
                elif bnd['typeID'] == 1:
                    targets.append((target, 3))
                else:
                    targets.append((0, 255))  # not modelled
            curves = {}
            for t, keys in _streamed(data['m_StreamedClip']['data']):
                if not (-1e30 < t < 1e30):
                    continue
                for idx, a, b, c, d in keys:
                    if 0 <= idx < len(targets):
                        curves.setdefault(idx, []).append((t, a, b, c, d))
            kept = [(targets[i][0], targets[i][1], segs) for i, segs in sorted(curves.items())
                    if targets[i][1] != 255 and targets[i][0] in table]
            if kept:
                out.append((owner, state, float(mc['m_StopTime']), kept))
    return out


def anim_section(level, owners):
    recs = anim_records(level, owners)
    if not recs:
        return b''
    data = bytearray(b'HRA1' + struct.pack('<I', len(recs)))
    for owner, state, length, curves in recs:
        data += ANIM_HEAD.pack(owner, state.encode('utf-8')[:31], length, len(curves))
        for target, kind, segs in curves:
            data += ANIM_CURVE.pack(target, kind, len(segs))
            for seg in segs:
                data += ANIM_SEGMENT.pack(*seg)
    return bytes(data)
