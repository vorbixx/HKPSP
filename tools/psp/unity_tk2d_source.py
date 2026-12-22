"""UnityPy stand-in for the AssetRipper server that tools/extract_room_tk2d.py reads (Client.search / request and
extract_crawler.Export): the same calls, read straight from the original assets, written in AssetRipper's JSON layout.

Collections are asset file names (level32, sharedassets9.assets), as AssetRipper names them, so keys stay
'<file>-<path id>.json'. A key the room's own visual export already holds is read from there unchanged, so the
supplement's hash anchors (room-visuals-map.json source_sha256) still match. Other objects are converted as
tools/psp/export_room_prefabs.py does: MonoBehaviours keep their script fields under m_Structure, vectors outside it
use m_X / m_Y / m_Z / m_W, and a GameObject lists m_Components[{m_Component}]. Texture pixel data is left out of the
JSON; request('/Assets/Image') returns the decoded texture as PNG.

    python -I tools/extract_room_tk2d.py --unitypy --source <room visuals> ...
"""
import hashlib
import io
import json
from pathlib import Path

from extract_crawler import write_asset


def _plain(v):
    """JSON-safe copy: bytes (pixel and stream data) are dropped."""
    if isinstance(v, dict):
        return {k: _plain(x) for k, x in v.items() if not isinstance(x, (bytes, bytearray, memoryview))}
    if isinstance(v, list):
        return [_plain(x) for x in v if not isinstance(x, (bytes, bytearray, memoryview))]
    return v


class UnityClient:
    """Client for one room: search() names its level file as the collection of a scene GameObject."""

    def __init__(self, source):
        import export_room_prefabs as erp
        self.assets = erp.Assets()
        self.source = Path(source)
        mapping = json.loads((self.source / 'room-visuals-map.json').read_bytes())
        levels = {k.rsplit('-', 1)[0] for k in mapping['source_sha256'] if k.startswith('level')}
        if len(levels) != 1:
            raise ValueError(f'{source}: expected one level in the room map, found {sorted(levels)}')
        self.level = levels.pop()

    def search(self, _name):
        return [dict(path={'C': self.level}, type='GameObject', name=_name, collection=self.level)]

    def mesh_rows(self, owner_keys, output):
        export = self.export(output)
        level = self.assets.file(self.level)
        rows = []
        for key in sorted(owner_keys):
            owner = int(key.removesuffix('.json').rsplit('-', 1)[1])
            if owner not in level.objects:
                # An owner of a joined additive boss level (tools/psp/additive_levels.py: ids shifted above the
                # room's own, Fungus1_04 Hornet 27890); its art comes from that level's own export, not this file.
                continue
            go = level.objects[owner].read_typetree()
            renderers = [ref['component']['m_PathID'] for ref in go['m_Component']
                         if not ref['component']['m_FileID'] and
                         level.objects[ref['component']['m_PathID']].type.name == 'MeshRenderer']
            if not renderers:
                continue
            if len(renderers) != 1:
                raise ValueError(f'{key}: expected one MeshRenderer')
            parts = export.components(self.level, owner)
            if 'tk2dSprite' not in parts:
                continue
            renderer, renderer_key = export.fetch(self.level, renderers[0])
            rows.append(dict(renderer=renderer_key, go=key, name=go['m_Name'],
                             serialized_enabled=bool(renderer['m_Enabled']), components=parts))
        return rows, export.hashes

    def request(self, endpoint, **query):
        if endpoint != '/Assets/Image':
            raise ValueError('UnityClient serves only /Assets/Image, not ' + endpoint)
        path = json.loads(query['Path'])
        f = self.assets.file(path['C'])
        image = f.objects[int(path['D'])].read().image
        out = io.BytesIO()
        image.save(out, format='PNG')
        return out.getvalue()

    def export(self, output):
        return UnityExport(self, output)


class UnityExport:
    """extract_crawler.Export over UnityPy: fetch / resolve / components, writing what it reads into output."""

    def __init__(self, client, output):
        self.client, self.output = client, Path(output)
        self.cache, self.hashes = {}, {}

    def _convert(self, f, obj):
        import export_room_prefabs as erp
        t = obj.read_typetree()
        if obj.type.name == 'MonoBehaviour':
            head = {k: v for k, v in t.items() if k.startswith('m_')}
            return dict(erp._ar(_plain(head)), m_Structure=_plain({k: v for k, v in t.items() if not k.startswith('m_')}))
        if obj.type.name == 'GameObject':
            t = dict(t)
            t['m_Components'] = [{'m_Component': c['component']} for c in t.pop('m_Component', [])]
        return erp._ar(_plain(t))

    def fetch(self, collection, asset_id):
        key = f'{collection}-{asset_id}.json'
        if key not in self.cache:
            own = self.client.source / key
            if own.is_file():  # the room export's own file: unchanged, so its anchor hash holds
                raw = own.read_bytes()
                # Export writes every fetched file into the output, and extract_room_tk2d reads FSMs from there.
                write_asset(self.output / key, raw)
            else:
                f = self.client.assets.file(collection)
                obj = f.objects.get(int(asset_id))
                if obj is None:
                    raise ValueError(f'Missing {key}')
                raw = json.dumps(self._convert(f, obj), ensure_ascii=False).encode()
                write_asset(self.output / key, raw)
            self.cache[key] = json.loads(raw)
            self.hashes[key] = hashlib.sha256(raw).hexdigest()
        return self.cache[key], key

    def resolve(self, collection, ref):
        if not ref['m_PathID']:
            raise ValueError('Missing required reference')
        fid = int(ref['m_FileID'])
        if fid:
            f = self.client.assets.file(collection)
            target = f.externals[fid - 1].path.replace('\\', '/').split('/')[-1]
        else:
            target = collection
        data, key = self.fetch(target, ref['m_PathID'])
        return data, key, target

    def components(self, collection, asset_id):
        from extract_crawler import native_component_kind
        go, key = self.fetch(collection, asset_id)
        result = {'GameObject': [key]}
        for item in go['m_Components']:
            try:
                data, key, c = self.resolve(collection, item['m_Component'])
            except ValueError:
                continue
            if 'm_Script' in data:
                script, _, _ = self.resolve(c, data['m_Script'])
                kind = script.get('m_ClassName')
            else:
                kind = native_component_kind(data)
            if kind is None:
                continue
            result.setdefault(kind, []).append(key)
        return result
