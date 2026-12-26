"""Fight every enemy of every room on the host build and tabulate the outcome per kind.

    python -I tools/psp/autofight_batch.py --data <data dir> --out <dir> [--rooms A,B] [--steps 1500] [--jobs 8]

Each room runs alone: survey "Tutorial_01 / <Room> fight wait=<steps>" (HKPSP_ROOM_SURVEY), host
build/psp/host/hkpsp-host.exe with an invulnerable autofight hero. Output:
  <out>/rooms.tsv   room, status (ok | stop: message), seconds
  <out>/owners.tsv  room, owner, kind, hp_start, hp_end, hits, dead (1 HealthManager death, 2 FSM exit: hp <= 0 then inactive)
  <out>/kinds.tsv   kind, rooms, owners, killed, hit_not_killed, never_hit, verdict
"""
import argparse
import collections
import concurrent.futures as cf
import json
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
KEEP_STATE = False


def run_room(host, data, out, room, steps, limit=300):
    folder = out / 'rooms' / room
    folder.mkdir(parents=True, exist_ok=True)
    survey = folder / 'survey.txt'
    survey.write_text(f'Tutorial_01\n{room} fight dream wait={steps}\n', encoding='ascii')
    env = dict(os.environ, HKPSP_ROOM_SURVEY=str(survey))
    start = time.time()
    try:
        proc = subprocess.run([str(host), '--data', str(data), '--assets', 'unused', '--source', 'unused',
                               '--room-ge', '--autofight', '--fast', '--frames', '2', '--every', '1', '--output', str(folder)],
                              env=env, capture_output=True, text=True, errors='replace', timeout=limit)
        log = proc.stdout + proc.stderr
        if 'FSM bank unavailable' in log:
            status = 'stop: FSM bank unavailable'
        else:
            status = 'ok' if proc.returncode == 0 else 'stop: ' + (log.strip().splitlines() or ['exit %d' % proc.returncode])[-1][:200]
    except subprocess.TimeoutExpired:
        log, status = '', 'stop: timeout %d s' % limit
    (folder / 'log.txt').write_text(log, encoding='utf-8')
    owners = {}
    kinds = {}
    state = folder / 'survey-state.jsonl'
    if state.exists():
        for line in state.open(encoding='utf-8', errors='replace'):
            try:
                row = json.loads(line)
            except ValueError:
                continue
            if row.get('scene') != room:
                continue
            for owner, value in (row.get('objects') or {}).items():
                if isinstance(value, dict) and value.get('kind'):
                    kinds.setdefault(owner, value['kind'])
            for owner, value in (row.get('authored_health') or {}).items():
                hp, dead, hits = value[0], value[1], value[2]
                # The killing hit can switch the object off before its combat body is read again (Brooding Mawlek kept
                # its last 21 hp here): the room object, inactive at 0 hp after hits, is the later state.
                gone = (row.get('objects') or {}).get(owner)
                if isinstance(gone, dict) and hits > 0 and not dead and hp > 0 and gone.get('hp') == 0 and not gone.get('active'):
                    hp, dead = 0, 1
                first = owners.setdefault(owner, [hp, hp, 0, 0, value[4], value[5]])
                # dead=2: the HealthManager left death to the owner's FSM (special death) and the owner is gone
                # after taking hits at hp <= 0 (Grimm leaves, Collector's death chain). Still active at hp <= 0 stays 0.
                # Or its FSM moved into a dead-end state at hp <= 0 (Grimm's Send NPC Event, Collector's Send Event).
                # Or, with hp left, its largest (control) FSM reached a dead end after hits: a scripted ending
                # (Radiance's Final Hit -> Ending Scene).
                ended = len(value) > 6 and bool(value[6])
                scripted = len(value) > 7 and bool(value[7])
                exit_ = not dead and hits > 0 and ((hp <= 0 and (not value[3] or ended)) or scripted)
                # The first death is the result: an owner that comes back afterwards (a respawned ghost) stays dead.
                if not first[3]:
                    first[1], first[2], first[3] = hp, hits, 2 if exit_ else int(bool(dead))
    # The per-step state log is ~30 MB a room; the tables keep what the batch needs (--keep-state keeps it).
    if state.exists() and not KEEP_STATE:
        state.unlink()
    return room, status, round(time.time() - start, 1), [
        (room, owner, kinds.get(owner, '?'), v[0], v[1], v[2], v[3], v[4], v[5]) for owner, v in owners.items()]


def newer_source(host):
    """The newest source file of the host's own checkout when it is newer than the executable, else None."""
    host = host.resolve()
    root = host.parents[3] if len(host.parents) > 3 and host.parent.name == 'host' else None
    if not root or not (root / 'src').is_dir() or not host.is_file():
        return None
    files = [f for d in ('src', 'include', 'psp/src', 'psp/include') for f in (root / d).glob('*.[ch]pp')]
    newest = max(files, key=lambda f: f.stat().st_mtime, default=None)
    return newest if newest and newest.stat().st_mtime > host.stat().st_mtime else None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--data', required=True)
    parser.add_argument('--out', required=True)
    parser.add_argument('--rooms', default='')
    parser.add_argument('--steps', type=int, default=1500)
    parser.add_argument('--jobs', type=int, default=8)
    parser.add_argument('--timeout', type=int, default=300, help='Seconds one room may run')
    parser.add_argument('--keep-state', action='store_true', help='Keep each room survey-state.jsonl')
    parser.add_argument('--host', default=str(ROOT / 'build/psp/host/hkpsp-host.exe'))
    args = parser.parse_args()
    newer = newer_source(Path(args.host))
    if newer and not os.environ.get('HKPSP_ALLOW_STALE_HOST'):
        sys.exit(f'{args.host} is older than {newer}: rebuild the host first (tools/psp/host-build.ps1)')
    global KEEP_STATE
    KEEP_STATE = args.keep_state
    data, out = Path(args.data), Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    rooms = [r for r in args.rooms.split(',') if r] or sorted(
        p.name for p in (data / 'scenes').iterdir() if p.is_dir() and p.name != 'Tutorial_01')
    results = []
    with cf.ThreadPoolExecutor(args.jobs) as pool:
        futures = [pool.submit(run_room, Path(args.host), data, out, room, args.steps, args.timeout) for room in rooms]
        for done, future in enumerate(cf.as_completed(futures), 1):
            results.append(future.result())
            if done % 25 == 0:
                print(f'{done}/{len(rooms)} rooms', flush=True)
    results.sort()
    with (out / 'rooms.tsv').open('w', encoding='utf-8') as f:
        f.write('room\tstatus\tseconds\towners\n')
        for room, status, seconds, rows in results:
            f.write(f'{room}\t{status}\t{seconds}\t{len(rows)}\n')
    per_kind = collections.defaultdict(lambda: dict(rooms=set(), owners=0, killed=0, hit=0, never=0))
    with (out / 'owners.tsv').open('w', encoding='utf-8') as f:
        f.write('room\towner\tkind\thp_start\thp_end\thits\tdead\tx\ty\n')
        for _, _, _, rows in results:
            for room, owner, kind, hp0, hp1, hits, dead, x, y in rows:
                f.write(f'{room}\t{owner}\t{kind}\t{hp0}\t{hp1}\t{hits}\t{dead}\t{x}\t{y}\n')
                base = kind.split(' (')[0].strip()
                k = per_kind[base]
                k['rooms'].add(room)
                k['owners'] += 1
                if dead:
                    k['killed'] += 1
                elif hits or hp1 != hp0:
                    k['hit'] += 1
                else:
                    k['never'] += 1
    with (out / 'kinds.tsv').open('w', encoding='utf-8') as f:
        f.write('kind\trooms\towners\tkilled\thit_not_killed\tnever_hit\tverdict\n')
        for kind, k in sorted(per_kind.items()):
            verdict = 'killed' if k['killed'] else 'hit-not-killed' if k['hit'] else 'never-hit'
            f.write(f"{kind}\t{len(k['rooms'])}\t{k['owners']}\t{k['killed']}\t{k['hit']}\t{k['never']}\t{verdict}\n")
    stops = sum(1 for r in results if r[1] != 'ok')
    print(f'{len(results)} rooms, {stops} stopped; {len(per_kind)} kinds -> {out}')
    unavailable = [room for room, status, _, _ in results if status.startswith('stop: FSM bank unavailable')]
    if unavailable:
        raise SystemExit('FSM bank unavailable in room logs: ' + ', '.join(unavailable))


if __name__ == '__main__':
    main()
