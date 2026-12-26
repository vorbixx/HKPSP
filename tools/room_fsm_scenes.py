"""Rooms on the general room approach -> their level file (FSM template externals). Others keep hand-ported objects.

Shared by the scene converter (room-fsms.bin / room-objects.bin) and the room art converter, which bakes the
serialized-inactive renderers these FSMs switch on (the runtime hides them until the FSM activates them).
"""
ROOM_FSM_SCENES = {'Crossroads_ShamanTemple': 'level76', 'Fungus3_02': 'level198', 'Fungus3_archive': 'level227', 'Fungus2_17': 'level182', 'Room_ruinhouse': 'level20', 'Crossroads_14': 'level53', 'Fungus2_05': 'level169', 'Crossroads_39': 'level69', 'Crossroads_06': 'level42', 'Crossroads_02': 'level38', 'Crossroads_42': 'level71', 'Crossroads_49': 'level79',
                   'Cinematic_Ending_A': 'level410', 'End_Credits': 'level415', 'End_Game_Completion': 'level418',
                   # Batch 2026-12-03: every action type supported (tools/psp/audit_all_room_fsms.py ready list). Cutscene_Boss_Door
                   # waits: its scene conversion needs the private Monomon mask sprites (_private/minimum-bosses).
                   'Crossroads_33': 'level64', 'RestingGrounds_02': 'level237',
                   'RestingGrounds_07': 'level242',
                   # Ready after GetColorRGBA and SetDamageHeroAmount (2026-12-03).
                   'Fungus2_09': 'level173', 'RestingGrounds_04': 'level239', 'Town': 'level7'}

# Rooms promoted automatically by tools/psp/promote_room_fsms.py: every action type supported (FSM audit of the
# shipped rooms) and tests/psp/room_fsm_check.py passed, normal and -Psp1000. Committed with the tool's output.
import json as _json
from pathlib import Path as _Path
_AUTO = _Path(__file__).with_name('room_fsm_auto.json')
# Required: without it a build silently ran room FSMs in 17 rooms instead of 354 (v0.3 and v0.3.1-test archives
# lacked the file, 2026-12-09).
if not _AUTO.is_file():
    raise FileNotFoundError(f'{_AUTO} is missing: the promoted room FSM list is required')
for _scene, _level in _json.loads(_AUTO.read_text(encoding='utf-8')).items():
    ROOM_FSM_SCENES.setdefault(_scene, _level)
