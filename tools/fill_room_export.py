"""Usage: python -I tools/fill_room_export.py <Scene> <levelN> <private-name>

Some shared room exports (_private/research/crossroads-scenes/<Scene>) lack Transforms their terrain JSON references
as children (a door's Prompt Marker in Room_shop and Mines_28), so the scene converter stops. This copies the room
into _private/minimum-obstacles/<private-name> (the shared export stays read-only) and fills every missing child
Transform, its GameObject and their children from the original level file, written in AssetRipper's JSON layout
(m_X/m_Y/m_Z/m_W vectors, m_Components). Map the scene to the copy in tools/eastern_rooms.py afterwards.

It also fills the GameObject and Transform chain of every FSM owner the export lacks. The export seeds from Collider2D
and SpriteRenderer only, so an owner with neither (Crossroads_06 Pop 263, a torch's Fire_pop spawn point) had no
Transform and tools/psp/export_room_objects.py placed it at (0,0): 2,135 such rows in 350 rooms, 869 named by FSM
actions (audit 2026-12-11, docs/tasks/psp-audio-distance-check.md).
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
        with p.open('rb') as f:
            head = f.read(8192)
        if b'"m_Children"' not in head:
            continue
        d = json.loads(p.read_text(encoding='utf-8'))
        for c in d.get('m_Children', []) if isinstance(d, dict) else []:
            if not c['m_FileID'] and not (terrain / f"{level}-{c['m_PathID']}.json").is_file():
                out.add(c['m_PathID'])
    return sorted(out)


def exported(room, name):
    return any((room / sub / name).is_file() for sub in ('visuals', 'terrain', 'tk2d', ''))


def missing_fsm_owners(room, level):
    """GameObjects that own a PlayMakerFSM in the export but have no JSON of their own anywhere in the room."""
    out = set()
    for sub in ('visuals', 'terrain', 'tk2d', ''):
        for p in (room / sub).glob(f'{level}-*.json'):
            # A PlayMakerFSM export has "m_Structure": { "fsm": in its first ~0.5 KB. Reading only the head keeps this
            # scan of every room file cheap: full reads cost the builder tens of minutes on a slow disk.
            with p.open('rb') as f:
                head = f.read(2048)
            if b'"m_Structure"' not in head or b'"fsm"' not in head:
                continue
            text = p.read_text(encoding='utf-8', errors='replace')
            go = int(((json.loads(text) or {}).get('m_GameObject') or {}).get('m_PathID') or 0)
            if go and not exported(room, f'{level}-{go}.json'):
                out.add(go)
    return sorted(out)


def missing_fsm_parts(room, level, level_file):
    """Return original FSM component and owner ids absent from the staged export."""
    out = set()
    for obj in level_file.objects.values():
        if obj.type.name != 'MonoBehaviour':
            continue
        data = obj.read_typetree()
        fsm = data.get('fsm')
        if not isinstance(fsm, dict):
            continue
        component = obj.path_id
        owner = int((data.get('m_GameObject') or {}).get('m_PathID') or 0)
        if owner and not exported(room, f'{level}-{owner}.json'):
            out.add(owner)
        if not exported(room, f'{level}-{component}.json'):
            out.add(component)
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
    added = fill_existing(out, level)
    print(scene, 'filled', len(added), sorted(added))
    return 0


def fill_existing(out, level):
    terrain = out / 'terrain'
    f = _level_file(level)
    todo = missing_children(terrain, level) + missing_fsm_parts(out, level, f)
    # The checkout's game copy (a link to the game in a player build); a developer checkout may also
    # carry the pinned UnityPy under _private/tools/boss-python, a player build has it installed.
    packages = ROOT / '_private/tools/boss-python'
    if packages.is_dir():
        sys.path.insert(0, str(packages))
    sys.path.insert(0, str(ROOT / 'tools/psp'))
    from export_room_fsms import lookup_names, room_fsms
    added = []
    scanned_lookups = False
    while todo or not scanned_lookups:
        if not todo:
            scanned_lookups = True
            fsms, _ = room_fsms(out / 'visuals', level, ROOT / '_private/fsm-templates')
            names = {name for _, _, fsm, _ in fsms for name in lookup_names(fsm)}
            if names:
                todo.extend(obj.path_id for obj in f.objects.values()
                            if obj.type.name == 'GameObject' and obj.read().m_Name in names
                            and not (terrain / f'{level}-{obj.path_id}.json').is_file())
            continue
        pid = todo.pop()
        p = terrain / f'{level}-{pid}.json'
        if p.is_file():  # terrain/ itself: the terrain converter reads only this folder
            continue
        obj = f.objects[pid]
        d = obj.read_typetree()
        layout = asset_ripper_layout(d)
        if obj.type.name == 'MonoBehaviour' and 'fsm' in layout:
            layout['m_Structure'] = {key: layout.pop(key) for key in
                                     ('fsm', 'fsmTemplate', 'eventHandlerComponentsAdded') if key in layout}
        p.write_text(json.dumps(layout, indent=1), encoding='utf-8'); added.append(pid)
        go = d.get('m_GameObject')
        if go and not go['m_FileID']:
            todo.append(go['m_PathID'])
        todo += [c['m_PathID'] for c in d.get('m_Children', []) if not c['m_FileID']]
        # A filled GameObject brings its Transform; a Transform brings its parents (FSM owners need the whole chain
        # for their world position).
        if obj.type.name == 'GameObject':
            for c in d.get('m_Component') or []:
                ref = c.get('component', c)
                if ref.get('m_FileID'):
                    continue
                component = f.objects[ref['m_PathID']]
                if component.type.name in ('Transform', 'RectTransform'):
                    todo.append(ref['m_PathID'])
                    continue
                if component.type.name == 'MonoBehaviour':
                    component_data = component.read_typetree()
                    if isinstance(component_data.get('fsm'), dict):
                        todo.append(ref['m_PathID'])
        father = d.get('m_Father')
        if father and not father['m_FileID'] and father['m_PathID']:
            todo.append(father['m_PathID'])
    return added


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
