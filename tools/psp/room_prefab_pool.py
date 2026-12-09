"""Pooled instances of the prefabs a room's FSMs spawn (CreateObject / SpawnObjectFromGlobalPool) without a scene twin.

Unity instantiates (or takes from ObjectPool) a fresh copy of the prefab each time; the PSP keeps a small fixed pool
per prefab instead. Every instance is a copy of the prefab's hierarchy with new object ids (from BASE up), its own
copies of the prefab's FSMs (object references inside them remapped to the instance) and object rows flagged 128
(pooled instance) whose root starts inactive. room-spawns.bin lists each instance under the prefab's (asset, path id);
the runtime spawns the first inactive one, so up to COUNT copies of a prefab can be alive at once.

Input: <room visuals>/prefabs/manifest.json and the prefab component JSON next to it (tools/supplement_spawn_prefabs.py).
"""
import copy
import json
from pathlib import Path

import export_room_fsms as erf

BASE = 60000      # object ids of pooled instances; scene path ids of shipped rooms stay far below
COUNT = 6         # live copies per prefab (Fungus2_04: 3 turrets, a spore lives up to 4.8 s, one shot per ~4 s)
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


def _remap(v, ids):
    if isinstance(v, dict):
        if isinstance(v.get('go'), int) and v['go'] in ids and len(v) <= 2:
            return dict(v, go=ids[v['go']])
        return {k: _remap(x, ids) for k, x in v.items()}
    if isinstance(v, list):
        return [_remap(x, ids) for x in v]
    return v


def pool(visuals, templates, twins, count=COUNT, base=BASE):
    """(fsms [(owner, name, fsm, source)], object rows, spawn rows [(asset, path id, instance root)]).
    twins: spawn rows of prefabs the scene already holds (tools/psp/room_spawns.py), which are not pooled."""
    folder = Path(visuals) / 'prefabs'
    path = folder / 'manifest.json'
    if not path.is_file():
        return [], [], []
    manifest = json.loads(path.read_text(encoding='utf-8'))
    twinned = {(a, p) for a, p, _ in twins}
    decoded = {}
    fsms, rows, spawns = [], [], []
    nxt = base
    for ref, entry in sorted(manifest.items()):
        asset, pid = ref.rsplit(':', 1)
        pid = int(pid)
        tree = entry['tree']
        # Only physical objects (a Rigidbody2D on the root: projectiles, thrown items). Messages, prompts and hit
        # effects keep their native presentation code.
        root = tree[0]['components']
        if (asset, pid) in twinned or not root.get('PlayMakerFSM') or not root.get('Rigidbody2D'):
            continue
        if asset not in decoded:
            # FileID 0 inside an asset file is that file: name its bare clip / snapshot refs (Room_Ouiji's pooled shade
            # FSM: Shade mixer snapshots 3856 / 3868), as export_room_fsms does for templates.
            decoded[asset] = [(g, n, dict(f, states=erf.name_template_clips(f.get('states'), asset)), s)
                              for g, n, f, s in erf.room_fsms(folder, asset, templates)[0]]
        gos = [_id(n['go']) for n in tree]
        own = [x for x in decoded[asset] if x[0] in gos]
        if not own:
            continue
        for _ in range(count):
            ids = {g: nxt + i for i, g in enumerate(gos)}
            nxt += len(gos)
            stack = []
            for n, g in zip(tree, gos):
                del stack[n['depth']:]
                parent = ids[stack[-1]] if stack else 0
                stack.append(g)
                col = _collider(folder, n['components'])
                has_fsm = any(x[0] == g for x in own)
                flags = POOLED | (2 if has_fsm else 0) | (1 if n['depth'] and n.get('active', True) else 0)
                if col:
                    flags |= 16 | (32 if col[1] else 0)
                rows.append(dict(owner=ids[g], parent=parent, renderer=0, collider=0, x=0.0, y=0.0,
                                 bounds=col[0] if col else [0.0] * 4, flags=flags, name=n['name'][:31]))
            for g, name, fsm, src in own:
                fsms.append((ids[g], name, _remap(copy.deepcopy(fsm), ids), src))
            spawns.append((asset, pid, ids[gos[0]]))
    return fsms, rows, spawns
