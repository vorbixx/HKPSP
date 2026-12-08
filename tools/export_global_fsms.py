"""Usage: python -I tools/export_global_fsms.py  (needs HKPSP_ASSETRIPPER; runs one AssetRipper session)

Export every PlayMaker FSM on the game's global prefabs and their whole hierarchies into _private/global-fsms/:
_GameCameras (CameraParent, HUD Camera with the HUD and HUD Blanker, CameraFade, Blanker Control), _GameManager and
the other root prefabs in resources.assets / globalgamemanagers.assets that room FSMs reach by name (GameCameras,
HUD Blanker, GameManager...). Same layout as tools/export_knight_fsms.py: manifest.json {"roots", "objects",
"fsms"} plus the exported component JSON next to it, so tools/psp/export_room_fsms.py can decode them.
"""
import json, shutil, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from assetripper_client import ROOT
from extract_crawler import Export
from extract_world_switch_session import run

OUT = ROOT / '_private/global-fsms'
# Root prefabs GameManager instantiates at boot (GameManager.Awake / GameCameras) that carry the FSMs room FSMs
# address: camera fades and the HUD Blanker, the HUD, the dialogue manager, the area title.
ROOTS = ('_GameCameras', '_GameManager', 'GameCameras', 'GameManager', 'Hud Canvas', 'DialogueManager',
         'Area Title Controller', '_UIManager')
COLLECTIONS = ('resources.assets', 'globalgamemanagers.assets')


def extractor(client, source, output):
    OUT.mkdir(parents=True, exist_ok=True)
    e = Export(client, OUT)
    roots, objects, fsms = [], [], []

    def walk(c, go_id, depth, parent):
        parts = e.components(c, go_id); go = e.cache[parts['GameObject'][0]]
        objects.append(dict(go=parts['GameObject'][0], name=go['m_Name'], active=go['m_IsActive'], depth=depth,
                            parent=parent, components=parts))
        for key in parts.get('PlayMakerFSM', []):
            s = e.cache[key].get('m_Structure') or {}
            f = s.get('fsm') or {}
            template = s.get('fsmTemplate') or {}
            entry = dict(component=key, go=parts['GameObject'][0], object=go['m_Name'], name=f.get('name'),
                         states=len(f.get('states') or []), template=None)
            if template.get('m_PathID'):
                try:
                    _, tk, _ = e.resolve(c, template); entry['template'] = tk
                except Exception as x:
                    entry['template'] = 'unresolved: ' + str(x)[:60]
            fsms.append(entry)
        for t in parts.get('Transform', []) + parts.get('RectTransform', []):
            for ch in e.cache[t].get('m_Children', []):
                tr, _tk, tc = e.resolve(c, ch); walk(tc, tr['m_GameObject']['m_PathID'], depth + 1, parts['GameObject'][0])

    for name in ROOTS:
        rows = [r for r in client.search(name) if r['type'] == 'GameObject' and r['name'] == name
                and r['collection'] in COLLECTIONS]
        for r in rows:
            # Already exported as part of an earlier root's hierarchy.
            if any(o['go'].endswith('-' + str(r['path']['D']) + '.json') for o in objects):
                continue
            coll = r['path']['C']
            start = len(objects)
            try:
                e.collection(coll)
                walk(coll, r['path']['D'], 0, None)
                roots.append(dict(name=name, collection=r['collection'], objects=len(objects) - start))
            except Exception as x:
                roots.append(dict(name=name, collection=r['collection'], error=str(x)[:120]))
    (OUT / 'manifest.json').write_text(json.dumps(dict(roots=roots, objects=objects, fsms=fsms), indent=1),
                                       encoding='utf-8')
    print('roots', roots, flush=True)
    print('global objects', len(objects), 'FSMs', len(fsms), flush=True)
    for f in fsms: print('  ', f['object'], '|', f['name'], f['states'], 'states', 'template' if f['template'] else '', flush=True)


if __name__ == '__main__':
    run(58441, ROOT / '_private/minimum-obstacles/global-session', scene='Tutorial_01', level=6,
        extractor=extractor)
    shutil.rmtree(ROOT / '_private/minimum-obstacles/tutorial_01-input', ignore_errors=True)
