"""Decode a room's battle-gate PlayMaker FSMs from our scene export into the public HK3DS FSM JSON shape and compile
them to an HFT1 table (tools/psp/compile_fsm_table.py, runtime include/fsm_table.hpp).

The action decoder follows decode_actions/decode_fsm in tools/fsm_extract.py of the public HK3DS
(github.com/silviognotti/HK3DS). Our export differs only in storage: one JSON file per Unity object, byte arrays as
int lists instead of hex strings, object references as {m_FileID, m_PathID} instead of {fileID}.

    python -I tools/psp/export_gate_fsms.py <scene object dir> --out gates.hft [--json gates.json]

Selection: FSMs on GameObjects tagged 'Battle Gate' (Crossroads_10: five BG Control, one Prayer gate Control).

Portions derived from HK3DS:

MIT License

Copyright (c) 2026 the HK3DS contributors

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
"""
import json
import os
import struct
import sys
import warnings
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compile_fsm_table import Table  # noqa: E402

PT = ['Integer', 'Boolean', 'Float', 'String', 'Color', 'ObjectReference', 'LayerMask', 'Enum', 'Vector2', 'Vector3',
      'Vector4', 'Rect', 'Array', 'Character', 'AnimationCurve', 'FsmFloat', 'FsmInt', 'FsmBool', 'FsmString',
      'FsmGameObject', 'FsmOwnerDefault', 'FunctionCall', 'FsmAnimationCurve', 'FsmEvent', 'FsmObject', 'FsmColor',
      'Unsupported', 'GameObject', 'FsmVector3', 'LayoutOption', 'FsmRect', 'FsmEventTarget', 'FsmMaterial',
      'FsmTexture', 'Quaternion', 'FsmQuaternion', 'FsmProperty', 'FsmVector2', 'FsmTemplateControl', 'FsmVar',
      'CustomClass', 'FsmArray', 'FsmEnum']


def as_bytes(v):
    return bytes.fromhex(v) if isinstance(v, str) else bytes(v or [])


def as_ints(v):
    if isinstance(v, str):
        b = bytes.fromhex(v)
        return list(struct.unpack('<%di' % (len(b) // 4), b))
    return [int(x) for x in v or []]


def num(x):
    if isinstance(x, (bool, int, float)):
        return x
    try:
        return float(x) if ('.' in str(x) or 'e' in str(x).lower()) else int(x)
    except (TypeError, ValueError):
        return x


def objref(v):
    if not isinstance(v, dict):
        return None
    pid = int(v.get('m_PathID', v.get('fileID', 0)) or 0)
    if not pid:
        return None
    # m_FileID != 0: an asset in another file (a prefab such as the temple's spawned Shaman Trapped,
    # sharedassets76.assets path 69). Keep the file index: as a bare path id it named an unrelated room object.
    fid = int(v.get('m_FileID', 0) or 0)
    return {'go': pid, 'file': fid} if fid else {'go': pid}


def used(d):
    return bool(int(d.get('useVariable', 0) or 0))


def fsmvar(d, kind):
    if d is None:
        return None
    if used(d):
        return {'var': d['name']} if d.get('name') else {'none': True}
    v = d.get('value')
    if kind in ('FsmGameObject', 'FsmObject', 'FsmMaterial', 'FsmTexture'):
        return objref(v)
    if isinstance(v, dict) and set(v) <= {'x', 'y', 'z', 'w', 'r', 'g', 'b', 'a'}:
        return {k: num(x) for k, x in v.items()}
    return num(v) if kind != 'FsmString' else v


LISTS = {'FsmString': 'fsmStringParams', 'FsmGameObject': 'fsmGameObjectParams', 'FsmVector3': 'fsmVector3Params',
         'FsmColor': 'fsmColorParams', 'FsmRect': 'fsmRectParams', 'FsmQuaternion': 'fsmQuaternionParams',
         'FsmObject': 'fsmObjectParams', 'FsmMaterial': 'fsmObjectParams', 'FsmTexture': 'fsmObjectParams',
         'FsmEnum': 'fsmEnumParams', 'FsmArray': 'fsmArrayParams', 'FsmVar': 'fsmVarParams'}


def decode_actions(ad, *, on_skip=None):
    names = ad.get('actionNames') or []
    if not names:
        return []
    starts = as_ints(ad['actionStartIndex'])
    types, pos, size = as_ints(ad['paramDataType']), as_ints(ad['paramDataPos']), as_ints(ad['paramByteDataSize'])
    pnames = ad.get('paramName') or []
    bd = as_bytes(ad.get('byteData'))
    enabled = ad.get('actionEnabled')
    en = [bool(x) for x in enabled] if isinstance(enabled, list) else (list(as_bytes(enabled)) or [True] * len(names))
    arr_sizes = as_ints(ad.get('arrayParamSizes'))

    def L(key):
        return ad.get(key) or []

    def byte_str(p, n):
        return bd[p:p + n].decode('utf-8', 'replace')

    def with_var(v, use, nm):
        return ({'var': nm} if nm else {'none': True}) if use else v

    def one(k):
        t = PT[types[k]] if 0 <= types[k] < len(PT) else str(types[k])
        p, n = pos[k], size[k]
        if t in ('Integer', 'LayerMask', 'Enum'):
            return struct.unpack_from('<i', bd, p)[0] if n >= 4 else 0
        if t == 'Boolean':
            return bool(bd[p]) if n else False
        if t == 'Float':
            return struct.unpack_from('<f', bd, p)[0]
        if t == 'String':
            if n:
                return byte_str(p, n)
            sp = L('stringParams')
            return sp[p] if 0 <= p < len(sp) and sp[p] is not None else ''
        if t in ('Vector2', 'Vector3', 'Vector4', 'Color', 'Rect', 'Quaternion'):
            return list(struct.unpack_from('<%df' % (n // 4), bd, p))
        if t in ('FsmFloat', 'FsmInt'):
            if n:
                v = struct.unpack_from('<f' if t == 'FsmFloat' else '<i', bd, p)[0]
                return with_var(v, bd[p + 4] if n > 4 else 0, byte_str(p + 5, n - 5))
            return fsmvar(L('fsmFloatParams' if t == 'FsmFloat' else 'fsmIntParams')[p], t)
        if t == 'FsmBool':
            if n:
                return with_var(bool(bd[p]), bd[p + 1] if n > 1 else 0, byte_str(p + 2, n - 2))
            return fsmvar(L('fsmBoolParams')[p], t)
        if t == 'FsmEvent':
            if n:
                return {'event': byte_str(p, n)}
            sp = L('stringParams')
            return {'event': sp[p]} if 0 <= p < len(sp) and sp[p] else None
        if t == 'FsmVector2':
            if n:
                v = list(struct.unpack_from('<2f', bd, p))
                return with_var(v, bd[p + 8] if n > 8 else 0, byte_str(p + 9, n - 9))
            return fsmvar(L('fsmVector2Params')[p], t)
        if t in ('FsmVector3', 'FsmColor', 'FsmQuaternion', 'FsmRect') and n:
            c = 3 if t == 'FsmVector3' else 4
            v = list(struct.unpack_from('<%df' % c, bd, p))
            return with_var(v, bd[p + 4 * c] if n > 4 * c else 0, byte_str(p + 4 * c + 1, n - 4 * c - 1))
        if t in LISTS:
            lst = L(LISTS[t]); d = lst[p] if p < len(lst) else None
            if t == 'FsmVar' and d:
                vn = d.get('variableName')
                if vn:
                    return {'var': vn}
                value_type = d.get('type')
                if value_type == 6:
                    vector = d.get('vector4Value') or {}
                    return [num(vector.get('x')), num(vector.get('y')), num(vector.get('z'))]
                return {'type': value_type, 'f': num(d.get('floatValue')),
                        'i': num(d.get('intValue')), 'b': num(d.get('boolValue')),
                        's': d.get('stringValue')}
            if t == 'FsmEnum' and d:
                return {'var': d['name']} if used(d) and d.get('name') else num(d.get('intValue'))
            if t == 'FsmArray' and d:
                return {'var': d['name']} if used(d) and d.get('name') else {
                    'array': d.get('type'), 'floats': d.get('floatValues'), 'ints': d.get('intValues'),
                    'strings': d.get('stringValues'), 'bools': d.get('boolValues')}
            return fsmvar(d, t)
        if t == 'FsmOwnerDefault':
            d = L('fsmOwnerDefaultParams')[p]
            if int(d.get('ownerOption', 0) or 0) == 0:
                return {'owner': True}
            g = d.get('gameObject') or {}
            return {'var': g['name']} if used(g) and g.get('name') else objref(g.get('value'))
        if t == 'FsmEventTarget':
            d = L('fsmEventTargetParams')[p]
            g = d.get('gameObject') or {}
            if int(g.get('ownerOption', 0) or 0) == 0:
                go = {'owner': True}
            else:
                gg = g.get('gameObject') or {}
                go = {'var': gg['name']} if used(gg) and gg.get('name') else objref(gg.get('value'))
            fn = d.get('fsmName') or {}
            return {'target': num(d.get('target')),
                    'fsmName': {'var': fn['name']} if used(fn) and fn.get('name') else fn.get('value'),
                    'go': go, 'children': bool(num((d.get('sendToChildren') or {}).get('value') or 0)),
                    'exclude': bool(num((d.get('excludeSelf') or {}).get('value') or 0))}
        if t == 'FunctionCall':
            # SendMessage / CallMethod: FunctionName with one parameter of parameterType (a literal or an FSM variable)
            # (Hatchling Spawn Hatch: TakeMP with the int variable Soul Cost).
            lst = L('functionCallParams'); d = lst[p] if p < len(lst) else None
            if not d:
                return None
            kind = d.get('parameterType') or 'None'
            out = {'function': d.get('FunctionName') or '', 'parameterType': kind}
            field = {'int': 'IntParameter', 'float': 'FloatParameter', 'bool': 'BoolParameter',
                     'string': 'StringParameter'}.get(kind)
            if field:
                v = d.get(field) or {}
                out['value'] = {'var': v['name']} if used(v) and v.get('name') else (
                    v.get('value') if kind == 'string' else num(v.get('value') or 0))
            return out
        if t == 'FsmProperty':
            # SetProperty / GetProperty: a component property by reflection (TargetObject's TargetTypeName.PropertyName),
            # with the value in the parameter of its type (a literal or an FSM variable).
            lst = L('fsmPropertyParams'); d = lst[p] if p < len(lst) else None
            if not d:
                return None
            obj = d.get('TargetObject') or {}
            out = {'type': (d.get('TargetTypeName') or '').rsplit('.', 1)[-1], 'property': d.get('PropertyName') or '',
                   'object': {'var': obj['name']} if used(obj) and obj.get('name') else objref(obj.get('value'))}
            for key, field in (('b', 'BoolParameter'), ('f', 'FloatParameter'), ('i', 'IntParameter'), ('s', 'StringParameter')):
                v = d.get(field) or {}
                out[key] = {'var': v['name']} if used(v) and v.get('name') else (v.get('value') if key == 's' else num(v.get('value')))
            return out
        if t == 'ObjectReference':
            lst = L('unityObjectParams')
            return objref(lst[p] if p < len(lst) else None)
        return {'unsupported': t}

    out = []
    def decode_parameter(index, action, parameter):
        try:
            return one(index)
        except Exception as error:
            if on_skip is not None:
                on_skip(action, parameter, error)
            return {'error': str(error)}

    for ai, nm in enumerate(names):
        e = starts[ai + 1] if ai + 1 < len(names) else len(types)
        params, k = {}, starts[ai]
        while k < e:
            t = PT[types[k]] if 0 <= types[k] < len(PT) else str(types[k])
            pname = pnames[k] if k < len(pnames) else str(k)
            # PlayMaker fills each of an action's fields once, from the first entry with its name; an action's
            # slice can carry stale entries left in the arrays (Crossroads_04 / Ruins1_04 / Ruins1_29 door
            # ListenForUp: a second eventTarget with no target data behind it; Crossroads_ShamanTemple's
            # Trigger2dEvent repeats collideLayer and sendEvent before storeCollider). Repeats and entries with no
            # name fill no field.
            if k < len(pnames) and not pname:
                k += 1
                continue
            if pname in params:
                if t == 'Array':
                    break
                k += 1
                continue
            if t == 'Array':
                if not (k < len(pos) and 0 <= pos[k] < len(arr_sizes)
                        and 0 <= arr_sizes[pos[k]] <= e - k - 1):
                    error = ValueError('array parameter extends outside its action or has no size')
                    if on_skip is not None:
                        on_skip(nm, pname, error)
                    params[pname] = {'error': str(error)}
                    break
                n = arr_sizes[pos[k]]
                params[pname] = [decode_parameter(k + 1 + j, nm, f'{pname}[{j}]') for j in range(n)]
                k += 1 + n
                continue
            params[pname] = decode_parameter(k, nm, pname)
            k += 1
        out.append({'type': nm.split('.')[-1], 'enabled': bool(en[ai]) if ai < len(en) else True, 'params': params})
    return out


VARIABLE_KINDS = (('floatVariables', 'float'), ('intVariables', 'int'), ('boolVariables', 'bool'),
                  ('stringVariables', 'string'), ('vector2Variables', 'vector2'), ('vector3Variables', 'vector3'),
                  ('gameObjectVariables', 'gameobject'), ('objectVariables', 'object'), ('colorVariables', 'color'),
                  ('enumVariables', 'enum'), ('arrayVariables', 'array'))


def decode_fsm(f, owner, *, scene=None):
    skips = []

    def report_skip(action, parameter, error):
        reason = type(error).__name__
        skips.append({'action': action, 'parameter': parameter, 'reason': reason})
        if scene is not None:
            print(f'{scene}: skipped {owner!r} {action}.{parameter} ({reason})', file=sys.stderr)
            if os.environ.get('HKPSP_STRICT') == '1':
                raise ValueError(f'{scene}: invalid FSM parameter {action}.{parameter}') from error
    vars_ = {}
    V = f.get('variables') or {}
    for key, kind in VARIABLE_KINDS:
        for d in V.get(key) or []:
            val = d.get('value')
            if kind in ('gameobject', 'object'):
                val = objref(val)
            elif kind in ('float', 'int'):
                val = num(val)
            elif kind == 'bool':
                val = bool(int(val or 0))
            elif kind == 'enum':
                val = num(d.get('intValue'))
            elif isinstance(val, dict):
                val = {k: num(x) for k, x in val.items() if not isinstance(x, dict)}
            vars_[d['name']] = {'type': kind, 'value': val}
    states = [{'name': st['name'],
               'transitions': [{'event': (t.get('fsmEvent') or {}).get('name'), 'to': t.get('toState')}
                               for t in st.get('transitions') or []],
               'actions': decode_actions(st['actionData'], on_skip=report_skip)} for st in f.get('states') or []]
    return {'fsm': f.get('name'), 'owner': owner, 'start': f.get('startState'),
            'restart': int(f.get('RestartOnEnable', 1) or 0),
            'events': [e.get('name') for e in f.get('events') or []],
            'global': [{'event': (t.get('fsmEvent') or {}).get('name'), 'to': t.get('toState')}
                       for t in f.get('globalTransitions') or []],
            'variables': vars_, 'states': states, **({'parameter_skips': skips} if skips else {})}


def gate_fsms(scene_dir, tag='Battle Gate', owners=None):
    """FSMs on GameObjects with this tag (or, when owners is given, on exactly those GameObject path ids), ordered by
    owner path id: [(owner_id, owner_name, fsm_json)]."""
    found = []
    for p in sorted(Path(scene_dir).glob('*-*.json')):
        j = json.loads(p.read_text(encoding='utf-8'))
        s = j.get('m_Structure')
        f = s.get('fsm') if isinstance(s, dict) else None
        if not (isinstance(f, dict) and 'states' in f):
            continue
        go = int((j.get('m_GameObject') or {}).get('m_PathID') or 0)
        g = p.with_name(f"{p.name.rsplit('-', 1)[0]}-{go}.json")
        if not go or not g.exists():
            continue
        gj = json.loads(g.read_text(encoding='utf-8'))
        if (go not in owners) if owners else (gj.get('m_TagString') != tag):
            continue
        if objref(s.get('fsmTemplate')):
            warnings.warn(f'{p.name}: templated FSM on {gj.get("m_Name")} skipped (template not exported)')
            continue
        found.append((go, gj.get('m_Name'), decode_fsm(f, gj.get('m_Name'), scene=scene_dir.parent.name)))
    found.sort(key=lambda x: x[0])
    return found


def main(argv=None):
    import argparse
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('scene_dir', type=Path)
    a.add_argument('--out', type=Path, required=True)
    a.add_argument('--json', type=Path)
    a.add_argument('--tag', default='Battle Gate')
    a.add_argument('--owner', type=int, action='append', help='select FSMs on this GameObject path id instead of by tag')
    a.add_argument('--sidecar', type=Path, help='write battle-gate-fsms.bin: HGF1, u32 n, u32 owner[n], HFT1')
    args = a.parse_args(argv)
    found = gate_fsms(args.scene_dir, args.tag, set(args.owner or ()))
    table = Table()
    for go, name, fsm in found:
        table.add_fsm(fsm)
        print(f'fsm {len(table.fsms) - 1}: owner {go} {name!r} {fsm["fsm"]} start {fsm["start"]} '
              f'states {len(fsm["states"])}')
    blob = table.pack()
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(blob)
    if args.sidecar:
        owners = [go for go, _, _ in found]
        args.sidecar.parent.mkdir(parents=True, exist_ok=True)
        args.sidecar.write_bytes(b'HGF1' + struct.pack(f'<I{len(owners)}I', len(owners), *owners) + blob)
    if args.json:
        args.json.write_text(json.dumps([dict(owner_id=go, **fsm) for go, _, fsm in found], indent=1), encoding='utf-8')
    print(f'{args.out}: {len(found)} FSMs, {len(blob)} B')
    return 0


if __name__ == '__main__':
    sys.exit(main())
