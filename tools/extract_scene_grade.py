"""Export an authored GradeMarker from UnityPy or verified original-player controls."""
import argparse
import hashlib
import json
import math
import struct
from pathlib import Path


def decode_marker(raw):
    # MonoBehaviour header through the empty aligned m_Name.
    if len(raw) < 48 or raw[28:32] != bytes(4):
        raise ValueError('Unsupported GradeMarker header')
    enabled, near, far, saturation = struct.unpack_from('<I3f', raw, 32)
    if enabled != 1 or not 0 <= near < far:
        raise ValueError('Unsupported inactive/radius GradeMarker')
    result = dict(maxIntensityRadius=near, cutoffRadius=far, saturation=saturation)
    offset = 48
    for channel in ('red', 'green', 'blue'):
        count, = struct.unpack_from('<I', raw, offset); offset += 4
        if not 2 <= count <= 32:
            raise ValueError('Unsupported GradeMarker curve')
        keys = []
        for _ in range(count):
            values = struct.unpack_from('<4fI2f', raw, offset); offset += 28
            if values[4] or not all(math.isfinite(v) for v in values):
                raise ValueError('Unsupported weighted/non-finite GradeMarker curve')
            keys.append(dict(zip(('time', 'value', 'inSlope', 'outSlope',
                                  'weightedMode', 'inWeight', 'outWeight'), values)))
        wrapping = struct.unpack_from('<3I', raw, offset)
        if wrapping[:2] != (2, 2) or wrapping[2] not in (0, 4):
            raise ValueError('Unsupported GradeMarker curve wrapping')
        offset += 12
        result[channel+'Channel'] = dict(m_Curve=keys)
    if len(raw) != offset+40:
        raise ValueError('Unsupported GradeMarker tail')
    values = struct.unpack_from('<10f', raw, offset)
    if not all(math.isfinite(v) for v in values):
        raise ValueError('Non-finite GradeMarker')
    result.update(ambientIntensity=values[0],
                  ambientColor=dict(zip('rgba', values[1:5])),
                  heroLightColor=dict(zip('rgba', values[5:9])), easeDuration=values[9])
    return result


def extract(original, component, transform, output):
    import UnityPy
    env = UnityPy.Environment(path=str(original.parent)); env.load_file(str(original))
    source = next(f for f in env.files.values() if getattr(f, 'name', '') == original.name)
    obj = source.objects[component]
    marker = decode_marker(obj.get_raw_data())
    pose = source.objects[transform].read_typetree()
    if pose['m_Father']['m_PathID'] or pose['m_GameObject']['m_PathID'] != obj.read_typetree(check_read=False)['m_GameObject']['m_PathID']:
        raise ValueError('Expected matching root GradeMarker transform')
    marker['position'] = [pose['m_LocalPosition'][c] for c in 'xyz']
    marker['source'] = dict(file=original.name, sha256=hashlib.sha256(original.read_bytes()).hexdigest(),
                            component=component, transform=transform, raw_sha256=hashlib.sha256(obj.get_raw_data()).hexdigest())
    output.write_text(json.dumps(marker, indent=2)+'\n')
    print(json.dumps(marker['source']))


def decode_observed_marker(controls, scene):
    """Read authored component fields, never the live camera's fitted values."""
    rows = [row for row in controls['sceneGrade']
            if row['scene'] == scene and row['active'] and
            row['component']['type'] == 'GradeMarker']
    if len(rows) != 1 or '/' in rows[0]['path']:
        raise ValueError('Expected one active root GradeMarker')
    row = rows[0]; fields = row['component']['fields']
    if fields['enableGrade'] is not True:
        raise ValueError('Expected enabled GradeMarker')
    marker = {name: fields[name] for name in
              ('maxIntensityRadius', 'cutoffRadius', 'saturation', 'ambientIntensity')}
    values = list(marker.values())
    marker['position'] = row['position']; values += marker['position']
    for name in ('ambientColor', 'heroLightColor'):
        rgba = fields[name]
        if len(rgba) != 4:
            raise ValueError('Expected GradeMarker RGBA')
        marker[name] = dict(zip('rgba', rgba)); values += rgba
    for name in ('redChannel', 'greenChannel', 'blueChannel'):
        curve = fields[name]
        if (curve['preWrapMode'] != 'ClampForever' or curve['postWrapMode'] != 'ClampForever'
                or not 2 <= len(curve['keys']) <= 32):
            raise ValueError('Unsupported observed GradeMarker curve')
        keys = [dict(time=k['time'], value=k['value'], inSlope=k['inTangent'],
                     outSlope=k['outTangent']) for k in curve['keys']]
        if any(a['time'] >= b['time'] for a, b in zip(keys, keys[1:])):
            raise ValueError('Unordered GradeMarker curve')
        marker[name] = dict(m_Curve=keys)
        values += [v for key in keys for v in key.values()]
    if (not all(math.isfinite(v) for v in values) or len(marker['position']) != 3 or
            not 0 <= marker['maxIntensityRadius'] < marker['cutoffRadius']):
        raise ValueError('Invalid observed GradeMarker')
    return marker


def extract_observed(controls, scene, output):
    raw = controls.read_bytes()
    provenance_path = controls.with_name('provenance.json')
    provenance_raw = provenance_path.read_bytes(); provenance = json.loads(provenance_raw)
    digest = hashlib.sha256(raw).hexdigest()
    if (not provenance['complete'] or provenance['configuration']['scene'] != scene or
            provenance['files'].get(controls.name) != digest):
        raise ValueError('Controls do not match completed source capture')
    marker = decode_observed_marker(json.loads(raw), scene)
    marker['source'] = dict(controls=controls.name, sha256=digest,
                           provenance_sha256=hashlib.sha256(provenance_raw).hexdigest(),
                           build=provenance['build'], scene=scene,
                           method='original-player authored GradeMarker fields')
    output.write_text(json.dumps(marker, indent=2)+'\n')
    print(json.dumps(marker['source']))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('original', type=Path, nargs='?')
    parser.add_argument('component', type=int, nargs='?')
    parser.add_argument('transform', type=int, nargs='?')
    parser.add_argument('output', type=Path, nargs='?')
    parser.add_argument('--controls', type=Path)
    parser.add_argument('--scene')
    parser.add_argument('--output', type=Path, dest='observed_output')
    args = parser.parse_args()
    if args.controls:
        if not args.scene or not args.observed_output or args.original:
            parser.error('--controls requires --scene and --output, without positional arguments')
        extract_observed(args.controls, args.scene, args.observed_output)
    else:
        if any(v is None for v in (args.original, args.component, args.transform, args.output)):
            parser.error('Expected original component transform output, or --controls --scene --output')
        extract(args.original, args.component, args.transform, args.output)
