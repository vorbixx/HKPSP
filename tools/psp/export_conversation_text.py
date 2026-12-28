"""Pack the conversations room FSMs start into the text pack.

A room FSM opens dialogue with DialogueBox.StartConversation(key, sheet); the game shows "@<sheet>/<key>" from
text.bin (src/tutorial.cpp RoomFsmBridge::conversation). Those keys were never packed, so lore tablets and other
FSM-driven conversations showed their bare key. This walks every room's FSMs (templates resolved, as
tools/psp/export_room_fsms.py does), takes the sheets StartConversation names (literal or the FSM variable's
value) and every string in the room's FSMs that is an entry of such a sheet (keys reach Convo Name through
variables, SetStringValue and SetFsmString), and writes them as a text fragment that tools/psp/pack_text.py packs.
Pages keep the original <page> breaks; lines wrap as the other dialogue converters do (convert_cornifer.wrap_text).

    python -I tools/psp/export_conversation_text.py [Scene ...]
"""
import argparse
import json
import os
import sys
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1])]
import export_room_fsms as erf  # noqa: E402
import text_fragment  # noqa: E402
import text_spec  # noqa: E402
from audit_all_room_fsms import ROOT, SCENES, level_of  # noqa: E402
from convert_cornifer import wrap_text  # noqa: E402

SHEETS = ROOT / '_private/research/english-text'
OUTPUT = ROOT / '_private/converted/room-conversations'
NOT_A_SHEET = {'UI'}
CONVERTED = ROOT / '_private/converted/hero/romfs/scenes'
# Shown by the area title and the journal code, never by DialogueBox.
NOT_A_CONVERSATION = NOT_A_SHEET | {'Titles', 'Journal'}


def strings(value):
    if isinstance(value, str):
        yield value
    elif isinstance(value, dict):
        for v in value.values():
            yield from strings(v)
    elif isinstance(value, list):
        for v in value:
            yield from strings(v)


def calls(value):
    """StartConversation parameter lists anywhere in an FSM."""
    if isinstance(value, dict):
        if value.get('methodName') == 'StartConversation' and isinstance(value.get('parameters'), list):
            yield value['parameters']
        for v in value.values():
            yield from calls(v)
    elif isinstance(value, list):
        for v in value:
            yield from calls(v)


def room_keys(found, sheets):
    """{(sheet, key)} a room's FSMs can start."""
    # Room-wide: the FSM that names the key (an inspect region) is often not the one that calls StartConversation
    # (Dream Dialogue, the DialogueManager), so keys and sheet names are matched across all of the room's FSMs.
    # A literal sheet parameter always counts; a sheet reached through a variable (Dream Dialogue: Sheet Name) is a
    # sheet name among the room's strings, except names FSMs also use for other things ("UI" is a layer and object
    # name: matching it packed inventory and charm names as conversations, Crossroads_ShamanTemple 2026-12-06).
    texts, named = set(), set()
    for _go, _name, fsm, _src in found:
        texts |= set(strings(fsm))
        for p in calls(fsm):
            sheet = p[1] if len(p) > 1 else {}
            if isinstance(sheet, dict) and sheet.get('s') in sheets:
                named.add(sheet['s'])
    named |= {t for t in texts if t in sheets and t not in NOT_A_SHEET}
    return {(sheet, t) for sheet in named for t in texts if t in sheets[sheet]}


def table_keys(data, sheets):
    """{(sheet, key)} in a converted room-fsms.bin. It also holds the FSMs of people who are spawned from a prefab
    (Zote, the Grimm Troupe) and of rooms that have no visuals export (Dream_Nailcollection, White_Palace_09)."""
    texts = {t.decode('utf-8', errors='replace') for t in data.split(b'\0')}
    if 'StartConversation' not in texts:
        return set()
    named = {t for t in texts if t in sheets and t not in NOT_A_CONVERSATION}
    return {(sheet, t) for sheet in named for t in texts if t in sheets[sheet]}


def owned():
    """Keys the other text fragments and text_spec.json already define."""
    import pack_text
    keys = {k.lstrip('@') for k in text_spec.load_spec()}
    for path in pack_text.FRAGMENTS:
        if path.parent != OUTPUT and path.is_file():
            keys |= set(json.loads(path.read_text(encoding='utf-8')))
    return keys


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('scenes', nargs='*')
    parser.add_argument('--audit', type=Path)
    args = parser.parse_args(argv)
    sheets = {k.replace('_', ' '): v for k, v in
              ((p.name[3:-len('-decrypted.xml')], text_spec.sheet_entries(p)) for p in SHEETS.glob('EN_*-decrypted.xml'))}
    if not sheets:
        raise SystemExit(f'No English sheets in {SHEETS}; run tools/psp/export_language_sources.py')
    scenes = args.scenes or sorted(d.name for d in SCENES.iterdir() if (d / 'visuals').is_dir())
    keys, failed = set(), []
    for name in scenes:
        v = SCENES / name / 'visuals'
        try:
            found, _ = erf.room_fsms(v, level_of(v), ROOT / '_private/fsm-templates')
            k = room_keys(found, sheets)
        except Exception as error:
            failed.append({'room': name, 'reason': 'conversation_fsm_scan_failed',
                           'detail': f'{type(error).__name__}: {error}'})
            print(name, 'FAILED', type(error).__name__, str(error)[:120], flush=True)
            continue
        if k:
            print(name, len(k), flush=True)
        keys |= k
    if not args.scenes and CONVERTED.is_dir():
        before = len(keys)
        for table in sorted(CONVERTED.glob('*/room-fsms.bin')):
            keys |= table_keys(table.read_bytes(), sheets)
        print('converted room tables add', len(keys) - before, 'texts', flush=True)
    if args.audit:
        args.audit.parent.mkdir(parents=True, exist_ok=True)
        args.audit.write_text(json.dumps({'exporter': 'conversation_text', 'skips': failed}, indent=2) + '\n',
                              encoding='utf-8')
    if failed and os.environ.get('HKPSP_STRICT') == '1':
        return 1
    by_sheet = {}
    for sheet, key in sorted(keys):
        by_sheet.setdefault(sheet, {})[key] = wrap_text(sheets[sheet][key]).replace('\f', '<page>')
    data = {f'{s}/{k}': t for s, texts in by_sheet.items() for k, t in texts.items()}
    # Keys another converter or text_spec.json already packs keep that text (Cornifer/CORNIFER_MEET is paged by
    # convert_cornifer): pack_text refuses two texts for one key.
    own = owned()
    data = {k: t for k, t in data.items() if k not in own}
    OUTPUT.mkdir(parents=True, exist_ok=True)
    (OUTPUT / text_fragment.NAME).write_text(json.dumps(data, indent=1, sort_keys=True, ensure_ascii=False) + '\n',
                                            encoding='utf-8', newline='\n')
    print('===', len(scenes), 'rooms,', len(data), 'conversation texts,', len(failed), 'failed')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
