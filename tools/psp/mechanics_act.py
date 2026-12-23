"""Mechanics check runner: stand at a named room object and use it like a player, with the FSM trace.

  python -I tools/psp/mechanics_act.py --data <data> --out <dir> Crossroads_05:Grub Bottle:a [Room:Name:u ...]
Buttons: a attack/jump, j jump, s attack while holding up, u up, i down, d dream nail. Output per case:
<out>/<room>-<n>/log.txt (act: lines), fsm-trace.tsv, frame-0001.png (after the action).
"""
import argparse, os, struct, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--data', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--host', default=str(ROOT / 'build/psp/host/hkpsp-host.exe'))
    ap.add_argument('--save-tool', default=str(ROOT / 'build/psp/route-legs/route_save.exe'))
    ap.add_argument('--wait', type=int, default=900)
    ap.add_argument('cases', nargs='+', help='Room:object name part:button')
    a = ap.parse_args()
    out = Path(a.out)
    for n, case in enumerate(a.cases):
        room, name, button = case.split(':')
        folder = out / f'{room}-{n}'
        folder.mkdir(parents=True, exist_ok=True)
        fixture = folder / 'replay-save.bin'
        save_args = [a.save_tool, 'write', str(fixture), 'Tutorial_01', '', '2000']
        if room == 'Room_shop':
            save_args.append('pd=slyRescued:1')
        elif room == 'Mines_33':
            save_args.append('pd=hasLantern:1')
        subprocess.run(save_args, check=True, capture_output=True, text=True)
        replay = folder / 'input.hkir'
        replay.write_bytes(b'HKIR0001' + struct.pack('<I', 0))
        survey = folder / 'survey.txt'
        sequence = button  # one button, or a comma sequence such as u,wait300,j,wait60,j
        survey.write_text(f'Tutorial_01\n{room} act={name},{sequence} wait={a.wait}\n{room} act={name},{sequence} wait={a.wait}\n', encoding='ascii')
        env = dict(os.environ, HKPSP_ROOM_SURVEY=str(survey), HKPSP_FSM_TRACE=str(folder / 'fsm-trace.tsv'))
        proc = subprocess.run([a.host, '--data', a.data, '--assets', 'unused', '--source', 'unused', '--room-ge',
                              '--fast', '--frames', '3', '--every', '1', '--output', str(folder),
                              '--replay', str(replay)],
                              env=env, capture_output=True, text=True, errors='replace', timeout=300)
        log = proc.stdout + proc.stderr
        (folder / 'log.txt').write_text(log, encoding='utf-8')
        acts = [line for line in log.splitlines() if line.startswith('act:')]
        print(case, 'exit', proc.returncode, '|', ' | '.join(acts) or log.strip().splitlines()[-1:])


if __name__ == '__main__':
    main()
