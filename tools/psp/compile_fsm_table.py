"""Compile PlayMaker FSM definitions (public HK3DS build_objs.py JSON) into a compact binary table (HFT1).

Design (docs/psp/best-port-plan.md section 3, option 2): their runtime keeps the JSON DOM resident (~32 B per node);
the PSP-1000 has ~0.8 MB headroom. Here every string (state, event, action type, param key, text) is interned once,
states/transitions/actions are fixed records with indices, and params are a tagged value tree.

Layout, little endian:
  header  'HFT1', u32 version, u32 counts[6] = strings, fsms, states, transitions, actions, value bytes
  strings u32 offsets[n] + utf-8 blob (NUL terminated)
  fsms    per fsm: u16 name, u16 start, u16 first_state, u16 states, u16 first_global, u16 globals, u16 vars, u16 pad
  states  per state: u16 name, u16 first_tr, u16 n_tr, u16 first_act, u16 n_act, u16 pad
  trans   per transition: u16 event, u16 target state (fsm-local)
  actions per action: u16 type, u8 enabled, u8 pad, u32 value offset (params tree)
  values  tagged tree: tag u8; 0 null, 1 false, 2 true, 3 f32, 4 i32, 5 string u16, 6 list u16 n + items,
          7 map u16 n + (u16 key, item)*
"""
import json, struct, sys
from pathlib import Path

TAGS = dict(null=0, false=1, true=2, f32=3, i32=4, str=5, list=6, map=7)


class Table:
    def __init__(self, share=False):
        # share: FSMs with identical states and global transitions (40 charm_show_if_collected, 18 equip_position...)
        # point at one copy of their state/transition/action records and keep only their own variables. The runtime
        # reads them through each FSM record's firstState / firstGlobal and keeps per-FSM state in the instance.
        # Below whole FSMs, equal params trees and equal runs of transitions, actions and states are stored once too:
        # the pooled copies of a prefab differ only where they name their own objects (Colosseum Gold: 2.24 -> 0.32 MB;
        # the game refuses a table over 1 MiB, and the PSP-1000 has no room for one).
        self.share, self.bodies = share, {}
        self.known_values, self.known_runs = {}, {}
        self.strings, self.index = [], {}
        self.fsms, self.states, self.trans, self.actions = [], [], [], []
        self.values = bytearray()

    def s(self, text):
        text = '' if text is None else str(text)
        if text not in self.index:
            self.index[text] = len(self.strings); self.strings.append(text)
        if len(self.strings) > 0xffff:
            raise ValueError('more than 65535 strings')
        return self.index[text]

    def value(self, v):
        out = self.values
        if v is None: out.append(TAGS['null'])
        elif v is True: out.append(TAGS['true'])
        elif v is False: out.append(TAGS['false'])
        elif isinstance(v, int) and -2**31 <= v < 2**31: out += struct.pack('<Bi', TAGS['i32'], v)
        elif isinstance(v, (int, float)): out += struct.pack('<Bf', TAGS['f32'], float(v))
        elif isinstance(v, str): out += struct.pack('<BH', TAGS['str'], self.s(v))
        elif isinstance(v, list):
            out += struct.pack('<BH', TAGS['list'], len(v))
            for x in v: self.value(x)
        elif isinstance(v, dict):
            out += struct.pack('<BH', TAGS['map'], len(v))
            for k, x in v.items():
                out += struct.pack('<H', self.s(k)); self.value(x)
        else:
            raise TypeError(type(v))

    def tree(self, v):
        """Offset of a params / variables tree."""
        at = len(self.values)
        self.value(v)
        if not self.share:
            return at
        known = self.known_values.setdefault(bytes(self.values[at:]), at)
        if known != at:
            del self.values[at:]
        return known

    def run(self, pool, items):
        """Index of a run of records in pool."""
        at = len(pool)
        if self.share and items:
            at = self.known_runs.setdefault((id(pool), tuple(items)), at)
        if at == len(pool):
            pool.extend(items)
        return at

    def add_fsm(self, d):
        states = d.get('states') or []
        local = {st.get('name'): i for i, st in enumerate(states)}
        key = json.dumps([states, d.get('global'), d.get('start')], sort_keys=True, default=str) if self.share else None
        if key in self.bodies:
            first_state, first_global, n_global = self.bodies[key]
            var_offset = self.tree(d.get('variables'))
            if d.get('restart', 1): var_offset |= 0x80000000
            self.fsms.append((self.s(d.get('fsm')), local.get(d.get('start'), 0), first_state, len(states),
                              first_global, n_global, var_offset))
            return
        globals_ = [(self.s(t.get('event')), local.get(t.get('to'), 0xffff)) for t in d.get('global') or []]
        first_global, n_global = self.run(self.trans, globals_), len(globals_)
        records = []
        for st in states:
            trans = [(self.s(t.get('event')), local.get(t.get('to'), 0xffff)) for t in st.get('transitions') or []]
            first_tr = self.run(self.trans, trans)
            actions = []
            for a in st.get('actions') or []:
                offset = self.tree(a.get('params'))
                actions.append((self.s(a.get('type')), 1 if a.get('enabled', True) else 0, offset))
            first_act = self.run(self.actions, actions)
            records.append((self.s(st.get('name')), first_tr, len(trans), first_act, len(actions)))
        first_state = self.run(self.states, records)
        if key is not None:
            self.bodies[key] = (first_state, first_global, n_global)
        var_offset = self.tree(d.get('variables'))
        if d.get('restart', 1): var_offset |= 0x80000000
        self.fsms.append((self.s(d.get('fsm')), local.get(d.get('start'), 0), first_state, len(states),
                          first_global, n_global, var_offset))

    def pack(self):
        for name, n in (('states', len(self.states)), ('transitions', len(self.trans)), ('actions', len(self.actions))):
            if n > 0xffff: raise ValueError(f'more than 65535 {name}')
        blob, offsets = bytearray(), []
        for text in self.strings:
            offsets.append(len(blob)); blob += text.encode('utf-8') + b'\0'
        out = bytearray(b'HFT1') + struct.pack('<7I', 1, len(self.strings), len(self.fsms), len(self.states),
                                               len(self.trans), len(self.actions), len(self.values))
        out += struct.pack(f'<{len(offsets)}I', *offsets) + blob
        out += b'\0' * (-len(out) % 4)
        for f in self.fsms: out += struct.pack('<6HI', *f)
        for s in self.states: out += struct.pack('<5H2x', *s)
        for t in self.trans: out += struct.pack('<2H', *t)
        for a in self.actions: out += struct.pack('<HB1xI', *a)
        return bytes(out + self.values)


def compile_room(obj_json, drop_types=(), only=()):
    """only: keep just FSMs with these names (a room's gate table holds 5 BG Control FSMs in ~6 KB)."""
    data = json.loads(Path(obj_json).read_text(encoding='utf-8'))
    table = Table()
    for d in data.get('fsms') or []:
        if only and d.get('fsm') not in only:
            continue
        if drop_types:
            d = dict(d, states=[dict(st, actions=[a for a in st.get('actions') or [] if a.get('type') not in drop_types])
                                for st in d.get('states') or []])
        table.add_fsm(d)
    return table


def main(argv=None):
    import argparse
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('obj_json', type=Path, nargs='+')
    p.add_argument('--out', type=Path)
    p.add_argument('--only', action='append', default=[], help='keep only FSMs with this name (repeatable)')
    a = p.parse_args(argv)
    for path in a.obj_json:
        t = compile_room(path, only=tuple(a.only)); blob = t.pack()
        print(f'{path.name}: fsms {len(t.fsms)} states {len(t.states)} transitions {len(t.trans)} '
              f'actions {len(t.actions)} strings {len(t.strings)} values {len(t.values)} B -> {len(blob)} B')
        if a.out:
            a.out.mkdir(parents=True, exist_ok=True)
            (a.out / (path.name.split('.')[0] + '.hft')).write_bytes(blob)
    return 0


if __name__ == '__main__':
    sys.exit(main())
