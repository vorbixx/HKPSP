"""Room spawn table (HRS1): prefabs a room FSM creates (CreateObject) that the room already holds as a scene object.

Unity instantiates a new copy of the prefab. The PSP has no prefab instancing yet; when the scene contains an object
with the prefab's name and the same FSMs (FSM names, and identical states and actions for FSMs that are not
templates), CreateObject restarts that object instead: the Shaman temple's spell cutscene creates the Shaman Trapped
prefab at the door, and the scene's own Shaman Trapped (2080) is its twin. Prefabs without a twin stay unspawned
(docs/approximations.md AP59).

Input: <room visuals>/prefabs/manifest.json (tools/supplement_spawn_prefabs.py).
Layout, little endian: 'HRS1', u32 n, then n records of char asset[48], u32 path id, u32 twin owner.
"""
import json
import struct
from pathlib import Path


def _fsms(directory, component_keys):
    out = []
    for key in component_keys:
        p = Path(directory) / key
        if not p.is_file():
            return None
        s = json.loads(p.read_text(encoding='utf-8')).get('m_Structure') or {}
        f = s.get('fsm') or {}
        template = s.get('fsmTemplate') or {}
        states = None if template.get('m_PathID') else tuple(
            (st['name'], tuple(st['actionData']['actionNames'])) for st in f.get('states', []))
        out.append((f.get('name'), states))
    return sorted(out, key=repr)


def _scene_fsms(visuals, owner):
    """FSM components of a scene GameObject, read from its m_Components."""
    for folder in (visuals, visuals.parent / 'terrain', visuals.parent / 'tk2d'):
        hits = list(folder.glob(f'level*-{owner}.json')) if folder.is_dir() else []
        if hits:
            g = json.loads(hits[0].read_text(encoding='utf-8'))
            prefix = hits[0].name.rsplit('-', 1)[0]
            keys = []
            for c in g.get('m_Components') or g.get('m_Component') or []:
                ref = c.get('component') or c.get('m_Component') or c
                k = f"{prefix}-{ref['m_PathID']}.json"
                if (folder / k).is_file():
                    s = json.loads((folder / k).read_text(encoding='utf-8')).get('m_Structure')
                    if isinstance(s, dict) and 'fsm' in s:
                        keys.append(k)
            return _fsms(folder, keys) if keys else None
    return None


def table(visuals, objects):
    """[(asset, path id, twin owner)]; objects: room object rows (owner, name) the runtime knows."""
    visuals = Path(visuals)
    path = visuals / 'prefabs/manifest.json'
    if not path.is_file():
        return []
    manifest = json.loads(path.read_text(encoding='utf-8'))
    rows = []
    for ref, entry in sorted(manifest.items()):
        root = entry['tree'][0]
        keys = root['components'].get('PlayMakerFSM') or []
        if not keys:
            continue
        want = _fsms(visuals / 'prefabs', keys)
        asset, pid = ref.rsplit(':', 1)
        twins = [o['owner'] for o in objects if o['name'] == entry['name'] and _scene_fsms(visuals, o['owner']) == want]
        if len(twins) == 1:
            rows.append((asset, int(pid), twins[0]))
    return rows


def pack(rows):
    data = bytearray(struct.pack('<4sI', b'HRS1', len(rows)))
    for asset, pid, owner in rows:
        name = asset.encode('utf-8')
        if len(name) > 47:
            raise ValueError('Asset name too long: ' + asset)
        data += struct.pack('<48sII', name, pid, owner)
    return bytes(data)
