"""Prefabs a room's FSMs spawn, read straight from the original assets (UnityPy), in the layout
tools/supplement_spawn_prefabs.py wrote through AssetRipper: <out>/manifest.json and one JSON file per GameObject
and component (<asset>-<path id>.json), which tools/psp/room_prefab_pool.py and export_room_fsms.room_fsms read.

The spawned prefabs are found as supplement_spawn_prefabs.spawn_refs does: CreateObject / SpawnObjectFromGlobalPool
assets, and GameObject variables a SetGameObject fills for a spawner. Components are written as AssetRipper did:
MonoBehaviours keep their script fields under m_Structure and are named by script class; vectors outside
m_Structure use m_X / m_Y / m_Z / m_W. A PlayMakerFSM read this way matches the AssetRipper export of the same
component field for field (Relic Get Msg, resources.assets 23733; only an editor state position differs in its
last float digit). Also writes _private/fsm-templates/<asset>-externals.json when it is missing.

    python -I tools/psp/export_room_prefabs.py --out <dir> Scene:levelN ...
Without --out each room's <room visuals>/prefabs is written (scene_source), replacing its manifest.
"""
import argparse
import json
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))
TEMPLATES = ROOT / '_private/fsm-templates'
SPAWNERS = ('CreateObject', 'SpawnObjectFromGlobalPool')
VEC = ({'x', 'y'}, {'x', 'y', 'z'}, {'x', 'y', 'z', 'w'})


def spawn_refs(found):
    """(asset, path id) of the prefabs these decoded FSMs spawn (supplement_spawn_prefabs.spawn_refs)."""
    refs = set()
    for _go, _name, fsm, _src in found:
        spawn_vars = set()
        for st in fsm['states']:
            for a in st['actions']:
                if a.get('type') in SPAWNERS:
                    g = (a.get('params') or {}).get('gameObject') or {}
                    if isinstance(g, dict) and g.get('var'):
                        spawn_vars.add(g['var'])
        for st in fsm['states']:
            for a in st['actions']:
                p = a.get('params') or {}
                if a.get('type') in SPAWNERS:
                    g = p.get('gameObject') or {}
                elif a.get('type') == 'SetGameObject' and (p.get('variable') or {}).get('var') in spawn_vars:
                    g = p.get('gameObject') or {}
                else:
                    continue
                if isinstance(g, dict) and g.get('asset') and g.get('go'):
                    refs.add((g['asset'], int(g['go'])))
    return sorted(refs)


def _ar(v):
    """AssetRipper's field style outside m_Structure: {x, y[, z[, w]]} -> {m_X, m_Y, ...}."""
    if isinstance(v, dict):
        if set(v) in VEC:
            return {'m_' + k.upper(): v[k] for k in ('x', 'y', 'z', 'w') if k in v}
        return {k: _ar(x) for k, x in v.items()}
    if isinstance(v, list):
        return [_ar(x) for x in v]
    return v


class Assets:
    def __init__(self):
        import export_enemy_particles as eep
        self.env, self.src = eep.environment()
        self.files = {}

    def file(self, name):
        if name not in self.files:
            self.env.load_file(str(self.src / name))
            self.files.update({getattr(x, 'name', ''): x for x in self.env.files.values()})
        return self.files[name]

    def script_class(self, f, mono):
        ref = mono.get('m_Script') or {}
        fid, pid = int(ref.get('m_FileID', 0)), int(ref.get('m_PathID', 0))
        if not pid:
            return 'MonoBehaviour'
        host = f if fid == 0 else self.file(f.externals[fid - 1].path.split('/')[-1])
        o = host.objects.get(pid)
        return (o.read_typetree().get('m_ClassName') if o else '') or 'MonoBehaviour'


def export(assets, asset, root, out):
    """Write the prefab's files into out; return its manifest entry."""
    f = assets.file(asset)
    ext = TEMPLATES / f'{asset}-externals.json'
    if not ext.is_file():
        TEMPLATES.mkdir(parents=True, exist_ok=True)
        ext.write_text(json.dumps([e.path.split('/')[-1] for e in f.externals]), encoding='utf-8')
    tree = []

    def write(pid, data):
        (out / f'{asset}-{pid}.json').write_text(json.dumps(data, ensure_ascii=False), encoding='utf-8')
        return f'{asset}-{pid}.json'

    def walk(go_id, depth):
        go = f.objects[go_id].read_typetree()
        comps, children = {}, []
        comps.setdefault('GameObject', []).append(write(go_id, _ar(go)))
        for c in go['m_Component']:
            pid = c['component']['m_PathID']
            o = f.objects.get(pid)
            if not o:
                continue
            t = o.read_typetree()
            if o.type.name == 'MonoBehaviour':
                kind = assets.script_class(f, t)
                head = {k: v for k, v in t.items() if k.startswith('m_')}
                data = dict(_ar(head), m_Structure={k: v for k, v in t.items() if not k.startswith('m_')})
            else:
                kind, data = o.type.name, _ar(t)
                if kind in ('Transform', 'RectTransform'):
                    children = [x['m_PathID'] for x in t.get('m_Children', [])]
            comps.setdefault(kind, []).append(write(pid, data))
        tree.append(dict(go=f'{asset}-{go_id}.json', name=go.get('m_Name', ''), active=bool(go.get('m_IsActive', 1)),
                         depth=depth, components=comps))
        for tr in children:
            walk(f.objects[tr].read_typetree()['m_GameObject']['m_PathID'], depth + 1)

    walk(root, 0)
    return {'key': f'{asset}-{root}.json', 'name': tree[0]['name'], 'tree': tree}


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--out', type=Path, help='write every room under <out>/<scene> instead of its visuals')
    a.add_argument('rooms', nargs='+', help='Scene:levelN')
    args = a.parse_args(argv)
    import export_room_fsms as erf
    from eastern_rooms import scene_source
    from assetripper_client import ROOT as SRC
    assets = Assets()
    failed = []
    for arg in args.rooms:
        scene, level = (x.strip() for x in arg.split(':'))
        t0 = time.time()
        try:
            vis = SRC / scene_source(scene) / 'visuals'
            found, _ = erf.room_fsms(vis, level, TEMPLATES)
            if not found:
                raise ValueError(f'no FSMs decoded from {vis} {level!r}')
            refs = spawn_refs(found)
            out = (args.out / scene) if args.out else vis / 'prefabs'
            out.mkdir(parents=True, exist_ok=True)
            manifest = {}
            for asset, pid in refs:
                manifest[f'{asset}:{pid}'] = export(assets, asset, pid, out)
            (out / 'manifest.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=1), encoding='utf-8')
            print(f'{scene}: {len(refs)} prefabs in {time.time() - t0:.1f} s', flush=True)
        except Exception as x:
            failed.append(scene)
            print(f'FAILED {scene}: {str(x)[:160]}', flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
