"""Crossroads_ShamanTemple in PPSSPP against docs/tasks/shaman-temple-done.md.

Runs the shipped EBOOT from saves at several quest stages with input tapes (tools/psp/write_input_tape.py) and reads
the room FSM state the game writes at the start and end of a test run (<run>/tutorial-{start,end}-room-fsms.csv,
psp/src/game_loop.cpp recordSaveState). The same rows as tests/shaman_temple_route_tests.cpp (host), plus no fog.

    python -I tests/psp/shaman_temple_ppsspp_check.py [--data build/psp/data-temple] [--psp1000]

Saves (build/psp/): temple-route.sav (shaman 0, no spell, entering at left1), temple-s3.sav, temple-s4.sav (Battle
Scene done), temple-s6.sav (Battle Scene and Bone Gate done); written from a real card save with the save editor.
"""
import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PY = sys.executable
MEETING, ORB, TRAPPED, BLOCKER, GATE, SUMMON_FLASH = '1835', '1836', '2080', '2861', '2144', '1832'
# Shiny Item White Waves (WaveEffectControl): grow, fade and switch off after the pickup.
WAVES = ('1874', '3639')
# Knight Get Fireball children lit during the pickup; their own FSM fades and destroys them.
WHITE_LIGHTS = ('2550', '2552')


def presses(key, count, gap=56):
    return [f'4:{key}', f'{gap}:0'] * count


ROUTES = {
    # Enter at left1, meet the Shaman (talk), take the spell orb, sit through the cutscene, get up.
    'route': ('temple-route.sav', 2400, ['60:0', '170:right', '30:0', '4:up', '60:0'] + presses('jump', 20)
              + ['30:left', '25:left+jump', '60:0'] + presses('jump', 30) + presses('left', 5) + ['120:0']),
    # From the bench: walk to the sleeping Shaman at the door and talk (second talk, shaman 3).
    'trapped': ('temple-s3.sav', 1400, ['60:0', '30:left', '30:0', '4:up', '60:0'] + presses('jump', 15) + ['60:0']),
    # Gate Shaman after Baldur (shaman 4): talk, the gate opens, shaman 6, he stays.
    'gate': ('temple-s4.sav', 1400, ['60:0', '30:left', '30:0', '4:up', '60:0'] + presses('jump', 15) + ['60:0']),
    # Enter through Crossroads_06 door1 as the player does (needs full data: --full-data); user 2026-12-02 saw the
    # pickup wave drawn as a steady glow only this way.
    'door': ('temple-door.sav', 1400, ['60:0', '4:up', '900:0']),
    # The user's own card save after the gate (shaman 6, 2026-12-02), full data: what the hardware showed.
    'user': ('user-temple-s6.sav', 600, ['600:0']),
    # Re-entry at shaman 6: stand where the gate Shaman was; no prompt, gate open.
    'reentry': ('temple-s6.sav', 600, ['60:0', '30:left', '200:0']),
    # Re-entry at shaman 6: walk through the open gate to the Meeting Shaman and talk (RETURNED).
    # Stand beside the Meeting Shaman, capture every 5th frame: his pixels must change on screen (the baked draw was
    # cached at its authored pose while the clip ran; user 2026-12-02: the Shamans were not animated).
    'idle': ('temple-route.sav', 345, ['60:0', '170:right', '115:0'], 5),
    'returned': ('temple-s6.sav', 1600, ['60:0', '160:left', '40:0', '4:up', '60:0'] + presses('jump', 12) + ['60:0']),
}


def read_state(path):
    head, objects = {}, {}
    for line in path.read_text(encoding='utf-8').splitlines():
        f = line.split(',')
        if len(f) == 2:
            head[f[0]] = f[1]
        elif len(f) == 6 and f[0].isdigit():
            objects.setdefault(f[0], {}).update(name=f[1], shown=f[2] == '1', solid=f[3] == '1', destroyed=f[4] == '1',
                                                state=f[5])
        elif len(f) == 5 and f[0] == 'anim':
            # Room-FSM animation: bound to the baked art, clip playing, sprite swaps during the run.
            objects.setdefault(f[1], {})['anim'] = dict(bound=f[2] == '1', clip=f[3], changes=int(f[4]))
        elif len(f) == 3 and f[0] == 'animclock':
            head['animSeconds'] = float(f[2])
        elif len(f) == 3 and f[0] == 'fsmalpha':
            # Opacity a room-FSM component sets (WaveEffectControl a = 1 - timer).
            objects.setdefault(f[1], {})['fsmalpha'] = float(f[2])
        elif len(f) == 3 and f[0] == 'drawn':
            # What the player sees (TutorialSession::visualAlpha), next to what the FSM says.
            objects.setdefault(f[1], {})['drawn'] = float(f[2])
    return head, objects


def drawn_mismatches(objects):
    """Room-FSM objects whose drawn art disagrees with their FSM visibility (shown but not drawn, or the reverse)."""
    return [f"{k} {o.get('name')}: shown={int(o.get('shown', False))} drawn={o['drawn']:.2f}" for k, o in sorted(objects.items())
            if 'drawn' in o and 'shown' in o and (o['shown'] and o.get('fsmalpha', 1.0) > 0) != (o['drawn'] > 0)] + [
        f"{k} {o.get('name')}: FSM alpha {o['fsmalpha']:.2f} drawn {o['drawn']:.2f}" for k, o in sorted(objects.items())
        if o.get('shown') and 'drawn' in o and 'fsmalpha' in o and abs(o['drawn'] - o['fsmalpha']) > .02]


def run(name, data, psp1000):
    save, frames, tape, *interval = ROUTES[name]
    interval = interval[0] if interval else frames // 2
    save = ROOT / 'build/psp' / save
    if not save.is_file():
        raise SystemExit(f'missing {save}')
    cfg = data / 'test-mode.cfg'; tape_path = data / 'residency-tape.hkir'
    old_cfg = cfg.read_bytes() if cfg.is_file() else None
    portable = ROOT / 'build/psp' / ('ppsspp-portable-1000' if psp1000 else 'ppsspp-portable')
    # The portable copy is made by ppsspp.ps1 on its first run; a fresh machine has no folder yet.
    (portable / 'memstick/PSP/GAME/HKPSP').mkdir(parents=True, exist_ok=True)
    (portable / 'memstick/PSP/GAME/HKPSP/tutorial.sav').write_bytes(save.read_bytes())
    try:
        subprocess.run([PY, '-I', str(ROOT / 'tools/psp/write_input_tape.py'), str(tape_path), *tape], check=True,
                       stdout=subprocess.DEVNULL)
        # HKPSP_TEST_MODE_EXTRA: more test-mode.cfg tokens (music_cue=<asset>:<path>, pcm_dump=<seconds>).
        extra = __import__('os').environ.get('HKPSP_TEST_MODE_EXTRA', '').split()
        cfg.write_text(f'frames={frames}\ncapture_interval={interval}\nrestore=save\n' + ''.join(t + '\n' for t in extra))
        before = set(Path(__import__('os').environ.get('HKPSP_RUN_ROOT') or ROOT / 'build/psp').glob('run-*'))
        cmd = ['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(ROOT / 'tools/psp/ppsspp.ps1'),
               '-Eboot', __import__('os').environ.get('HKPSP_EBOOT') or str(ROOT / 'psp/EBOOT.PBP'), '-Data', str(data), '-TimeoutSec', '900']
        if psp1000:
            cmd.append('-Psp1000')
        subprocess.run(cmd, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        runs = sorted(set(Path(__import__('os').environ.get('HKPSP_RUN_ROOT') or ROOT / 'build/psp').glob('run-*')) - before)
    finally:
        tape_path.unlink(missing_ok=True)
        if old_cfg is not None:
            cfg.write_bytes(old_cfg)
    if not runs:
        raise SystemExit(f'{name}: no PPSSPP run')
    r = runs[-1]
    if (r / 'error.txt').is_file():
        raise SystemExit(f'{name}: {r}: ' + (r / 'error.txt').read_text(errors='replace'))
    return r, read_state(r / 'tutorial-start-room-fsms.csv'), read_state(r / 'tutorial-end-room-fsms.csv')


failures = 0


def check(ok, row, what):
    global failures
    print(('ok  ' if ok else 'FAIL'), f' row {row:<3}', what, flush=True)
    failures += not ok


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('--data', type=Path, default=ROOT / 'build/psp/data-temple')
    a.add_argument('--full-data', type=Path, default=ROOT / 'build/psp/package/PSP/GAME/HKPSP/data',
                   help='data with every room, for routes that start outside the temple')
    a.add_argument('--psp1000', action='store_true')
    args = a.parse_args()
    results = {name: run(name, args.full_data if name in ('door', 'user') else args.data, args.psp1000) for name in ROUTES}

    def shown(o, k): return o.get(k, {}).get('shown', False)
    def solid(o, k): return o.get(k, {}).get('solid', False)

    for name, (r, (sh, so), (eh, eo)) in results.items():
        print(f'-- {name}: {r.name}  start shaman={sh.get("shaman")} end shaman={eh.get("shaman")} '
              f'conversation={eh.get("conversation")} prompt={eh.get("prompt")}', flush=True)
        check(not shown(so, SUMMON_FLASH) and not shown(eo, SUMMON_FLASH), '6', f'{name}: no baked summon glow (fog)')
        bad = drawn_mismatches(so) + drawn_mismatches(eo)
        check(not bad, 'all', f'{name}: every FSM object is drawn exactly when its FSM shows it' + (f' ({bad[:4]})' if bad else ''))
        secs = eh.get('animSeconds', 0.0)
        check(secs > 1.0, 'all', f'{name}: room-FSM clips get scaled time ({secs:.1f} s; user 2026-12-02: no animations)')
        hand = (sh.get('handShaman', '0'), eh.get('handShaman', '0'))
        check(hand == ('0', '0'), 'all', f'{name}: no hand-made Shaman drawn besides the room FSM objects {hand} '
              '(user 2026-12-02: a second Shaman stood at the meeting spot)')
        miss = eh.get('missingHeroClip', '')
        check(not miss, 'all', f'{name}: every hero clip the room FSMs play is in the hero bank' + (f' (missing {miss!r}; user 2026-12-02: '
              'he ran in place instead of lying after the spell)' if miss else ''))

    def animates(o, k):
        a = o.get(k, {}).get('anim') or {}
        return a.get('bound', False) and a.get('changes', 0) >= 5
    # The talking Shaman must visibly animate (user 2026-12-02: "the Shaman has no animation").
    for name, owner, who in (('route', MEETING, 'Meeting Shaman'), ('trapped', TRAPPED, 'sleeping Shaman'),
                             ('gate', BLOCKER, 'gate Shaman'), ('returned', MEETING, 'Meeting Shaman (RETURNED)')):
        eo = results[name][2][1]
        a = eo.get(owner, {}).get('anim')
        check(animates(eo, owner), 'anim', f'{name}: {who} animates on its art ({a})')

    r, (sh, so), (eh, eo) = results['route']
    check(shown(so, MEETING) and not shown(so, TRAPPED), '1', 'entry before the spell: Meeting Shaman, no sleeping Shaman')
    check(not shown(so, BLOCKER) and solid(so, GATE), '2', 'entry: no gate Shaman, Bone Gate shut')
    check('SHAMAN_MEET' in eh.get('conversation', ''), '1', 'the meeting talk ran (SHAMAN_MEET)')
    check(eh.get('shaman') == '2' and eh.get('fireballLevel') == '1', '1', 'spell taken: shaman 2, fireballLevel 1')
    check(not shown(eo, MEETING) and not shown(eo, ORB), '1', 'Meeting Shaman and the orb gone after the spell')
    check(shown(eo, TRAPPED), '7', 'sleeping Shaman at the door right after the spell, same visit')
    check(eh.get('prompt') == TRAPPED, '7', 'Listen prompt at the sleeping Shaman')
    # Check Fall (spell cutscene): HUD Blanker black while the hero is moved, then EaseColor fades it back over 3 s
    # (user 2026-12-02: the port teleported first, then darkened). metrics.csv transition_fade is the drawn sheet.
    import csv
    fade = [float(x['transition_fade']) for x in csv.DictReader(open(r / 'metrics.csv'))]
    black, partial = sum(v >= .99 for v in fade), sum(.05 < v < .95 for v in fade)
    check(black >= 30 and partial >= 20, '1', f'spell cutscene: screen black ({black} frames), then fades back ({partial} frames)')
    # Knight Get Fireball white_light / white_light 1: "fade and destroy" eases Colour to 0 over .5 s, then DestroySelf
    # (user 2026-12-02: the pink haze stayed over the room after the spell).
    lights = {k: (eo.get(k, {}).get('destroyed'), eo.get(k, {}).get('drawn')) for k in WHITE_LIGHTS}
    check(all(v[0] and not v[1] for v in lights.values()), '6', f'pickup white lights faded and destroyed (fog) {lights}')
    waves = {k: (eo.get(k, {}).get('shown'), eo.get(k, {}).get('drawn')) for k in WAVES}
    check(all(not v[0] and not v[1] for v in waves.values()), '1',
          f'pickup glow (White Wave) off and not drawn after the pickup (user 2026-12-02: glow stayed) {waves}')

    from PIL import Image, ImageChops
    r = results['idle'][0]
    # Screen box left of the standing hero, where the Meeting Shaman stands (hero at x 24.77, view 24.77).
    box = (190, 170, 228, 230)
    ims = [Image.open(r / f'frame-{i:04d}.ppm').convert('RGB').crop(box) for i in range(300, 345, 5)]
    moving = [ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 16 else 0).histogram()[255]
              for a, b in zip(ims, ims[1:])]
    check(sum(m > 15 for m in moving) >= 4, 'anim', f'idle: Meeting Shaman pixels change on screen {moving}')

    r, (sh, so), (eh, eo) = results['trapped']
    check(shown(so, TRAPPED), '7', 'sleeping Shaman present on entry at shaman 3')
    check('SHAMAN_TRAPPED' in eh.get('conversation', ''), '7', 'talking to the sleeping Shaman (SHAMAN_TRAPPED_*)')

    r, (sh, so), (eh, eo) = results['gate']
    check(shown(so, BLOCKER) and not shown(so, TRAPPED) and solid(so, GATE), '2', 'shaman 4: gate Shaman present, sleeping one gone, gate shut')
    check('SHAMAN_OPEN_GATE' in eh.get('conversation', '') and eh.get('shaman') == '6', '3', 'gate talk: SHAMAN_OPEN_GATE, shaman 6')
    check(not shown(eo, GATE) and not solid(eo, GATE), '3', 'Bone Gate open (hidden, not solid)')
    check(shown(eo, BLOCKER), '4', 'gate Shaman stays for the rest of the visit')
    check(eo.get(BLOCKER, {}).get('drawn', 0) > 0, '4', 'and is drawn after the gate opens (user 2026-12-02: he vanished)')

    r, (sh, so), (eh, eo) = results['reentry']
    check(not shown(eo, BLOCKER) and not solid(eo, BLOCKER), '4', 'gate Shaman disabled on re-entry at shaman 6')
    check(eh.get('prompt') == '0', '4', 'no prompt left at the gate on re-entry')
    check(not shown(eo, GATE) and not solid(eo, GATE), '3', 'Bone Gate stays open on re-entry')

    r, (sh, so), (eh, eo) = results['returned']
    check(shown(so, MEETING), '5', 'Meeting Shaman back in the temple at shaman 6')
    check('SHAMAN_RETURN' in eh.get('conversation', ''), '5', 'Meeting Shaman speaks the RETURNED line')

    print(f'{"FAILED" if failures else "passed"}: {failures} failed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
