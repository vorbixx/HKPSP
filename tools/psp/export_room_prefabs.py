"""Prefabs a room's FSMs spawn, read straight from the original assets (UnityPy), in the layout
tools/supplement_spawn_prefabs.py wrote through AssetRipper: <out>/manifest.json and one JSON file per GameObject
and component (<asset>-<path id>.json), which tools/psp/room_prefab_pool.py and export_room_fsms.room_fsms read.

The spawned prefabs are found as supplement_spawn_prefabs.spawn_refs does: CreateObject / SpawnObjectFromGlobalPool
assets, including GameObject variable defaults and values assigned by SetGameObject. Components are written as AssetRipper did:
MonoBehaviours keep their script fields under m_Structure and are named by script class; vectors outside
m_Structure use m_X / m_Y / m_Z / m_W. A PlayMakerFSM read this way matches the AssetRipper export of the same
component field for field (Relic Get Msg, resources.assets 23733; only an editor state position differs in its
last float digit). Also writes _private/fsm-templates/<asset>-externals.json when it is missing.

    python -I tools/psp/export_room_prefabs.py --out <dir> Scene:levelN ...
Without --out each room's <room visuals>/prefabs is written (scene_source), replacing its manifest.
"""
import argparse
import json
import os
import sys
import time
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))
TEMPLATES = Path(os.environ.get('HKPSP_FSM_TEMPLATES') or ROOT / '_private/fsm-templates')
from component_fields import DIRECT_ROOM_SPAWNS, SPAWN_FIELDS, TIMED_ROOM_SPAWNS, references

SPAWNERS = DIRECT_ROOM_SPAWNS | TIMED_ROOM_SPAWNS
ROOM_POOL_FLINGS = {('resources.assets', 4231), ('resources.assets', 7254), ('sharedassets10.assets', 200),
                    ('sharedassets32.assets', 223), ('sharedassets34.assets', 197)}
VEC = ({'x', 'y'}, {'x', 'y', 'z'}, {'x', 'y', 'z', 'w'})


def spawn_refs(found):
    """Find prefab references in enabled spawns, including possible local variable values."""
    refs = set()
    for _owner, _name, fsm, _source in found:
        values = defaultdict(list)
        for name, variable in (fsm.get('variables') or {}).items():
            if variable.get('type') in ('gameobject', 'object'):
                values[name].append(variable.get('value'))
        actions = [action for state in fsm['states'] for action in state['actions']
                   if action.get('enabled', True)]
        for action in actions:
            params = action.get('params') or {}
            if action.get('type') == 'SetGameObject' and isinstance(params.get('variable'), dict):
                name = params['variable'].get('var')
                if name:
                    values[name].append(params.get('gameObject'))
        for action in actions:
            kind = action.get('type')
            if kind in SPAWNERS or kind in ('FlingObjectsFromGlobalPool', 'SpawnRandomObjects'):
                params = action.get('params') or {}
                for field in SPAWN_FIELDS & params.keys():
                    for target in references(params[field], values):
                        ref = (target.get('asset'), int(target['go']))
                        if ref[0] and (kind in SPAWNERS or ref in ROOM_POOL_FLINGS):
                            refs.add(ref)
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
                structure = {k: v for k, v in t.items() if not k.startswith('m_')}
                template = structure.get('fsmTemplate') or {}
                if template.get('m_FileID', 0) == 0 and template.get('m_PathID'):
                    template_object = f.objects.get(int(template['m_PathID']))
                    if template_object:
                        template_data = _ar(template_object.read_typetree())
                        write(int(template['m_PathID']), template_data)
                data = dict(_ar(head), m_Structure=structure)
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


def export_template(assets, asset, file_id, path_id, *, output=None):
    """Writes the FSM template file_id:path_id referenced from a prefab of `asset` into TEMPLATES; False if absent.
    Same-file references of spawned UI/effect prefabs are looked up in resources.assets too."""
    output = Path(output) if output is not None else TEMPLATES
    f = assets.file(asset)
    own = output / f'{asset}-externals.json'
    if not own.is_file():  # room_fsms resolves the prefab's FileIDs through these
        output.mkdir(parents=True, exist_ok=True)
        own.write_text(json.dumps([Path(str(e.path).replace('\\', '/')).name for e in f.externals]), encoding='utf-8')
    hosts = []
    if 0 < file_id <= len(f.externals):
        hosts.append(f.externals[file_id - 1].path.replace('\\', '/').split('/')[-1])
    hosts.extend((asset, 'resources.assets'))
    hosts = list(dict.fromkeys(hosts))
    checked = set()
    candidates = list(hosts)
    for host in getattr(assets, 'files', {}):
        name = Path(str(host).replace('\\', '/')).name
        if name not in candidates:
            candidates.append(name)
    for host in candidates:
        if host in checked:
            continue
        checked.add(host)
        try:
            host_file = assets.file(host)
        except (KeyError, FileNotFoundError):
            continue
        o = host_file.objects.get(path_id)
        if o is not None:
            data = o.read_typetree()
            if not isinstance(data.get('fsm', (data.get('m_Structure') or {}).get('fsm')), dict):
                continue
            output.mkdir(parents=True, exist_ok=True)
            (output / f'{host}-{path_id}.json').write_text(json.dumps(data), encoding='utf-8')
            ext = output / f'{host}-externals.json'
            if not ext.is_file():
                hf = assets.file(host)
                ext.write_text(json.dumps([Path(str(e.path).replace('\\', '/')).name for e in hf.externals]),
                               encoding='utf-8')
            print(f'exported FSM template {host}-{path_id} on demand', flush=True)
            return True
    return False


CORPSE_SCRIPTS = {'EnemyDeathEffects', 'EnemyDeathEffectsUninfected', 'EnemyDeathEffectsBlackKnight',
                  'EnemyDeathEffectsBubble',
                  # Both override only EmitEffects (Assembly-CSharp): the base RecieveDeathEvent still leaves the corpse
                  # and writes the journal. The dream warriors' corpse FSM sends GHOST DEFEAT.
                  'EnemyDeathEffectsNoEffect', 'EnemyDeathEffectsDung'}


def corpse_refs(assets, level, owners=None):
    from export_room_health import component_prefab_refs
    fields = {script: ('corpsePrefab',) for script in CORPSE_SCRIPTS}
    only = {} if owners is None else {'owners': owners}
    for asset, path, data in component_prefab_refs(assets, level, fields, details=True, **only):
        owner = data['m_GameObject']['m_PathID']
        point = data.get('corpseSpawnPoint') or {}
        flags = sum(1 << bit for bit, field in enumerate(('isCorpseRecyclable', 'rotateCorpse',
                                                          'corpseFacesRight', 'lowCorpseArc')) if data.get(field))
        yield (level, owner, asset, path, flags, point.get('x', 0), point.get('y', 0), data.get('corpseFlingSpeed', 0))


def room_fsms_with_templates(assets, erf, scene_dir, level, templates_dir, **kwargs):
    """Export room-level FSM templates discovered from the level externals, then resolve again."""
    strict = os.environ.pop('HKPSP_STRICT', None)
    try:
        found, missing = erf.room_fsms(scene_dir, level, templates_dir, **kwargs)
    finally:
        if strict is not None:
            os.environ['HKPSP_STRICT'] = strict
    attempted = set()
    for template in missing:
        fid, pid = template['template']
        host = template.get('level', level)
        reference = host, fid, pid
        if reference in attempted:
            continue
        attempted.add(reference)
        if not export_template(assets, host, fid, pid, output=templates_dir):
            if os.environ.get('HKPSP_STRICT') == '1':
                raise erf.MissingFsmTemplate(
                    scene_dir.parent.name if scene_dir.name == 'visuals' else scene_dir.name,
                    template['owner'], template['name'], fid, pid)
    if missing:
        found, missing = erf.room_fsms(scene_dir, level, templates_dir, **kwargs)
    return found, missing


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--out', type=Path, help='write every room under <out>/<scene> instead of its visuals')
    a.add_argument('--audit', type=Path)
    a.add_argument('rooms', nargs='+', help='Scene:levelN')
    args = a.parse_args(argv)
    import additive_levels
    import export_room_fsms as erf
    from export_room_health import hit_prefab_refs
    from eastern_rooms import scene_source
    from assetripper_client import ROOT as SRC
    assets = Assets()
    failed = []
    skips = []
    for arg in args.rooms:
        scene, level = (x.strip() for x in arg.split(':'))
        t0 = time.time()
        stage = 'room-fsm-input'
        try:
            vis = SRC / scene_source(scene) / 'visuals'
            if not vis.is_dir():
                from promote_room_fsms import visuals
                vis = visuals(scene)
            input_skips = defaultdict(int)
            found, missing = room_fsms_with_templates(
                assets, erf, vis, level, TEMPLATES, input_skips=input_skips)
            for reason, count in sorted(input_skips.items()):
                skips.extend(dict(room=scene, reason=f'{stage}:{reason}') for _ in range(count))
            for template in missing:
                skips.append(dict(room=scene, reason='missing-fsm-template', owner=template['owner']))
            if not vis.is_dir():
                raise ValueError(f'missing room visuals: {vis}')
            stage = 'prefab-discovery'
            refs = set(spawn_refs(found))
            refs.update(hit_prefab_refs(assets, level))
            corpses = list(corpse_refs(assets, level))
            for name, _folder, _base in additive_levels.levels(vis):
                refs.update(hit_prefab_refs(assets, name))
                corpses.extend(corpse_refs(assets, name))
            refs.update((row[2], row[3]) for row in corpses)
            if not found and not refs:
                stage = 'room-fsm-input'
                raise ValueError(f'no FSMs or hit prefabs decoded from {vis} {level!r}')
            out = (args.out / scene) if args.out else vis / 'prefabs'
            out.mkdir(parents=True, exist_ok=True)
            manifest = {}
            prefab_owners = set()
            nested_corpses = set()  # corpses of enemies that are prefabs themselves (Grub Mimic out of its bottle)
            pending = sorted(refs)
            while pending:
                asset, pid = pending.pop()
                key = f'{asset}:{pid}'
                if key in manifest:
                    continue
                stage = 'prefab-export'
                entry = manifest[key] = export(assets, asset, pid, out)
                owners = [int(Path(node['go']).stem.rsplit('-', 1)[1]) for node in entry['tree']]
                pending.extend(sorted(set(hit_prefab_refs(assets, asset, owners))))
                corpse_rows = list(corpse_refs(assets, asset, owners))
                nested_corpses.update(corpse_rows)
                pending.extend(sorted({(row[2], row[3]) for row in corpse_rows}))
                new_owners = {(asset, owner) for owner in owners} - prefab_owners
                prefab_owners.update(new_owners)
                if new_owners and any('PlayMakerFSM' in node['components'] for node in entry['tree']):
                    nested = None
                    for _ in range(8):
                        try:
                            nested, gone = erf.room_fsms(out, asset, TEMPLATES, prefab_asset=asset)
                            # Without HKPSP_STRICT a missing template is only listed, and the script was lost from
                            # the prefab (Nosk's corpse never sent BOSS DEATH): export it and decode again.
                            if any([export_template(assets, asset, *t['template']) for t in gone]):
                                nested, gone = erf.room_fsms(out, asset, TEMPLATES, prefab_asset=asset)
                            for t in gone:
                                skips.append(dict(room=scene, reason='missing-fsm-template', owner=t['owner']))
                                print(f'{scene}: {asset} owner {t["owner"]} has no FSM template {t["template"]}', flush=True)
                            break
                        except erf.MissingFsmTemplate as error:
                            # 2026-12-20: templates of nested spawns (bottles, Flamebearers, Text Press) are known
                            # only once their prefab is exported, after template discovery ran. Export it here.
                            if not export_template(assets, asset, error.file_id, error.path_id):
                                raise
                    if nested is None:
                        raise ValueError(f'{asset}: FSM templates still missing after on-demand export')
                    pending.extend(spawn_refs(row for row in nested if (asset, row[0]) in new_owners))
            stage = 'manifest-write'
            (out / 'manifest.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=1), encoding='utf-8')
            # An enemy with two EnemyDeathEffects (the Mantis Lords) still leaves one corpse: HealthManager uses the first.
            (out / 'corpse-links.json').write_text(json.dumps(sorted(set(corpses))), encoding='utf-8')
            (out / 'nested-corpse-links.json').write_text(json.dumps(sorted(nested_corpses)), encoding='utf-8')
            print(f'{scene}: {len(manifest)} prefabs in {time.time() - t0:.1f} s', flush=True)
        except erf.MissingFsmTemplate as error:
            failed.append(scene)
            skips.append(dict(room=scene, reason='missing-fsm-template', owner=error.owner))
            print(f'FAILED {scene}: {error}', flush=True)
        except Exception as x:
            failed.append(scene)
            skips.append(dict(room=scene, reason=f'{stage}:{type(x).__name__}'))
            print(f'FAILED {scene}: {str(x)[:160]}', flush=True)
    if args.audit:
        args.audit.parent.mkdir(parents=True, exist_ok=True)
        args.audit.write_text(json.dumps(dict(exporter='room-prefabs', skips=skips), indent=2) + '\n', encoding='utf-8')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
