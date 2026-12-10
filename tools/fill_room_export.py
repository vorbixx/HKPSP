"""Usage: python -I tools/fill_room_export.py <Scene> <levelN> <private-name>

Some shared room exports (_private/research/crossroads-scenes/<Scene>) lack Transforms their terrain JSON references
as children (a door's Prompt Marker in Room_shop and Mines_28), so the scene converter stops. This copies the room
into _private/minimum-obstacles/<private-name> (the shared export stays read-only) and fills every missing child
Transform, its GameObject and their children from the original level file, written in AssetRipper's JSON layout
(m_X/m_Y/m_Z/m_W vectors, m_Components). Map the scene to the copy in tools/eastern_rooms.py afterwards.
"""
import json
import os
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))


def asset_ripper_layout(v):
    if isinstance(v, dict):
        if v and set(v) <= {'x', 'y', 'z', 'w'}:
            return {'m_' + k.upper(): x for k, x in v.items()}
        out = {k: asset_ripper_layout(x) for k, x in v.items()}
        if isinstance(out.get('m_Component'), list):
            out['m_Components'] = [{'m_Component': c.get('component', c)} for c in out.pop('m_Component')]
        return out
    if isinstance(v, list):
        return [asset_ripper_layout(x) for x in v]
    return v


def missing_children(terrain, level):
    out = set()
    for p in terrain.glob(f'{level}-*.json'):
        d = json.loads(p.read_text(encoding='utf-8'))
        for c in d.get('m_Children', []) if isinstance(d, dict) else []:
            if not c['m_FileID'] and not (terrain / f"{level}-{c['m_PathID']}.json").is_file():
                out.add(c['m_PathID'])
    return sorted(out)


_ENV = {}


def _level_file(level):
    """The original level file, from one UnityPy environment per process: tools/fill_all_rooms.py fills every
    room-FSM room in one run, and a fresh environment per room cost its load each time."""
    if 'env' not in _ENV:
        import UnityPy
        from watcher_unity import AlignedGenerator
        from managed_dlls import load_managed
        src = ROOT / '_private/original/Hollow Knight/hollow_knight_Data'
        env = UnityPy.Environment(path=str(src)); g = AlignedGenerator('6000.0.61f1')
        load_managed(g, str(src / 'Managed')); env.typetree_generator = g
        _ENV.update(env=env, src=src)
    env, src = _ENV['env'], _ENV['src']
    f = next((x for x in env.files.values() if getattr(x, 'name', '') == level), None)
    if f is None:
        env.load_file(str(src / level)); f = next(x for x in env.files.values() if getattr(x, 'name', '') == level)
    return f


def main(argv):
    # --into-existing: fill an already staged copy in place (a gate room the route export recovered art into);
    # replacing it would drop that art.
    into_existing = '--into-existing' in argv
    scene, level, name = [a for a in argv if a != '--into-existing']
    out = ROOT / '_private/minimum-obstacles' / name
    if into_existing:
        if not (out / 'terrain').is_dir():
            raise SystemExit(f'{out} is not staged yet; run the route export first')
    elif out.exists():
        shutil.rmtree(out)
    # Hard links: the fill only adds files, never rewrites the shared ones, and a full copy is ~65 MB per room
    # (295 rooms would take ~19 GB). Falls back to a copy across volumes.
    def link(src, dst):
        try:
            os.link(src, dst)
        except OSError:
            shutil.copy2(src, dst)
    if not into_existing:
        shutil.copytree(ROOT / '_private/research/crossroads-scenes' / scene, out, copy_function=link)
    terrain = out / 'terrain'
    todo = missing_children(terrain, level)
    if not todo:
        print(scene, 'no missing children'); return 0
    # The checkout's game copy (a link to the game in a player build); a developer checkout may also
    # carry the pinned UnityPy under _private/tools/boss-python, a player build has it installed.
    packages = ROOT / '_private/tools/boss-python'
    if packages.is_dir():
        sys.path.insert(0, str(packages))
    f = _level_file(level)
    added = []
    while todo:
        pid = todo.pop()
        p = terrain / f'{level}-{pid}.json'
        if p.is_file():
            continue
        d = f.objects[pid].read_typetree()
        p.write_text(json.dumps(asset_ripper_layout(d), indent=1), encoding='utf-8'); added.append(pid)
        go = d.get('m_GameObject')
        if go and not go['m_FileID']:
            todo.append(go['m_PathID'])
        todo += [c['m_PathID'] for c in d.get('m_Children', []) if not c['m_FileID']]
    print(scene, 'filled', len(added), sorted(added))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
