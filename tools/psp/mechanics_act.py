"""Mechanics check runner: stand at a named room object and use it like a player, with the FSM trace.

  python -I tools/psp/mechanics_act.py --data <data> --out <dir> Crossroads_05:Grub Bottle:a [Room:Name:u ...]
Buttons: a attack, s attack while holding up, u up (then confirm presses), d dream nail. Output per case:
<out>/<room>-<n>/log.txt (act: lines), fsm-trace.tsv, frame-0001.png (after the action).
"""
import argparse, os, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--data', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--host', default=str(ROOT / 'build/psp/host/hkpsp-host.exe'))
    ap.add_argument('--wait', type=int, default=900)
    ap.add_argument('cases', nargs='+', help='Room:object name part:button')
    a = ap.parse_args()
    out = Path(a.out)
    for n, case in enumerate(a.cases):
        room, name, button = case.split(':')
        folder = out / f'{room}-{n}'
        folder.mkdir(parents=True, exist_ok=True)
        survey = folder / 'survey.txt'
        survey.write_text(f'Tutorial_01\n{room} act={name},{button} wait={a.wait}\n', encoding='ascii')
        env = dict(os.environ, HKPSP_ROOM_SURVEY=str(survey), HKPSP_FSM_TRACE=str(folder / 'fsm-trace.tsv'))
        proc = subprocess.run([a.host, '--data', a.data, '--assets', 'unused', '--source', 'unused', '--room-ge',
                               '--fast', '--frames', '2', '--every', '1', '--output', str(folder)],
                              env=env, capture_output=True, text=True, errors='replace', timeout=300)
        log = proc.stdout + proc.stderr
        (folder / 'log.txt').write_text(log, encoding='utf-8')
        acts = [line for line in log.splitlines() if line.startswith('act:')]
        print(case, 'exit', proc.returncode, '|', ' | '.join(acts) or log.strip().splitlines()[-1:])


if __name__ == '__main__':
    main()
