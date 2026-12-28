"""Enemy FSMs the game runs instead of leaving them out of the room table.

Enemies listed in scene.bin run natively and their FSMs (and their children's) are left out of room-fsms.bin. An FSM
named here, on the enemy object itself, stays in the table: src/tutorial.cpp (bindFsmEnemies) runs it and the native
actor of the matching kind keeps the body, health, recoil and hero contact (2026-12-06: Crawler, the Crawlid's
Walk / Start L / Start R / Maintain with WalkLeftRight; first one, Crossroads_01 Crawler 1).
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fsm_body_kinds import BOSS_PREFABS, KINDS as FSM_BODY_KINDS  # noqa: E402

# chaser: the Vengefly (Buzzer) Idle / Startle / Chase / Stop FSM (2026-12-06).
# Bouncer Control: the Gruzzer's angle flight and side bonks (2026-12-06).
# Zombie Swipe: the Wandering Husk / Hornhead attack over the native Walker (2026-12-06).
# spitter: the Aspid's Idle / Distance Fly / Fly Back / Fire / Fire Dribble (2026-12-06).
# Fungus Flyer: the Ambloom's Sleep / Wake / Idle / Spit (2026-12-06).
# Native actors own their body FSMs by default.  Only these controller FSMs are
# duplicated by the native adapter and must stay out of the room table.
FSM_DENY = {
    'Big Fly Control', 'bouncer_control', 'Remove on battle start',
    'Shift Based On Hero Pos', 'Damage Control', 'Death',
}

# Retained legacy names are kept for callers and diagnostics; admission below
# is deny-based so sensors, regions and otherwise unlisted FSMs are preserved.
FSM_RUN = {'Crawler', 'chaser', 'Bouncer Control', 'Zombie Swipe', 'spitter', 'Fungus Flyer', 'Jellyfish',
           'Shroom Brawler', 'Slam Effects',
           'Fungoon baby', 'Jellyfish Baby',
           'Blocker Control',  # Elder Baldur over its native body: clip, invincibility, shots (2026-12-08)
           'Random Frame',  # Jellyfish Baby Inert: random start frame (Tk2dPlayFrame), Z shift, IdleBuzzV2 (2026-12-07)
           'Moss Walker', 'Pigeon', 'Mozzie', 'Acid Walker',
           'Mossy Control', 'Fungus Zombie Attack', 'Moss Knight Control',  # Greenpath Mosscreep / Maskfly / Mosquito / Durandoo / Moss Charger (2026-12-07)
           'Ruins Sentry',  # City of Tears Husk Sentry over the native C-encounter body (2026-12-07)
           'Ruins Sentry Fat',  # Heavy Sentry: jump (Launch y 30, In Air -> LAND by contacts), charge (2026-12-07)
           'Flying Sentry Nail',  # Flying Sentry: flies on its FSM, Lost Hero Check / Go Upper / sensors kept below it (2026-12-07)
           'Worm Control',  # Goam: retained Worm FSM drives the native Enemy B body
           }
# Enemies with no native code on the shared FsmBody: their FSMs (tools/psp/fsm_body_kinds.py).
FSM_RUN |= {f for kind in FSM_BODY_KINDS for f in kind['fsms']}
# Native controller names are not room-run FSMs even when a body-kind registry
# lists them; an explicit registry entry can still opt one back in for a kind.
FSM_RUN -= FSM_DENY
# Fungoon baby: Sleep / Wake / Idle / Bump (2026-12-06)


# Rooms whose enemies stay native: Crossroads_ShamanTemple has no PSP-1000 heap left for them (2026-12-06: the temple
# door route ends in bad_alloc at the RoomIndex build with the temple's enemy FSMs, passes without them).
NATIVE_ROOMS = {'Crossroads_ShamanTemple'}

# Town mechanisms are admitted to their authored room FSMs; native adapters suppress themselves
# through RoomFsmOwnerQuery once those owners are governed at runtime.
NATIVE_ROOM_OWNERS = {}

def native_room_owners(scene):
    return set(NATIVE_ROOM_OWNERS.get(scene, ()))


# FSMs on objects below a kept enemy FSM stay too: they are the enemy's sensors and helpers and talk to it with
# SetFsmBool / SendEvent (Moss Walker Wake Range sets its 'Wake Range'; Maskfly Hero Range / Enemy Range set the
# Pigeon's bools, Waker Activate wakes it). Without them the enemy never left Rest / Idle (2026-12-06).
# Events SendEnemyMessageTrigger and the enemy_message template send to an enemy (decompiled SendEnemyMessageTrigger,
# enemy_message Event: GO UP / GO DOWN / GO LEFT / GO RIGHT). An FSM on a kept enemy that takes one of them (the shared
# flyer_receive_direction_msg template, walker_go) is that enemy's receiver and runs with it, whatever its name: generic
# names such as 'FSM' are shared with unrelated objects, so the rule is per owner, not by name.
DIRECTION_EVENTS = ('GO UP', 'GO DOWN', 'GO LEFT', 'GO RIGHT')

# Same GameObject, but not a direction receiver or a descendant. Generic FSM names must never opt in other owners.
CONTROLLER_HELPERS = {
    'Ruins Sentry Fat': {'Shift Based On Hero Pos'},
    'Big Fly Control': {'bouncer_control'},
    'Hatcher': {'Remove on battle start'},
    'IK Control': {'Spawn Balloon', 'Shake Projectiles U', 'Shake Projectiles R', 'Shake Projectiles L',
                   'FSM', 'Stun Control', 'Shake Token Control'},
}


def takes_direction(fsm):
    """True when a state or global transition of the decoded FSM fires on a direction event."""
    trs = [t for st in fsm.get('states') or [] for t in st.get('transitions') or []]
    trs += list(fsm.get('globalTransitions') or fsm.get('global_transitions') or [])
    return any(isinstance(t, dict) and t.get('event') in DIRECTION_EVENTS for t in trs)


def run(found, native, scene, under, parent, *, prefabs=None):
    """Table entries left in: not on or below a native enemy, a kept enemy FSM, an enemy-message receiver on a kept
    enemy, a same-owner controller helper, a Heavy Sentry entry-position helper, or an FSM below a kept enemy."""
    owner_fsms = {}
    for entry in found: owner_fsms.setdefault(entry[0], set()).add(entry[2].get("fsm"))
    bosses = {owner for owner, prefab in (prefabs or {}).items() if owner in native and prefab in BOSS_PREFABS}
    def admitted(entry):
        if entry[0] in bosses:
            return True
        if entry[2].get("fsm") == "FSM" and "IK Control" not in owner_fsms.get(entry[0], set()): return False
        return keep(entry, native, scene)
    kept = {id(entry) for entry in found if admitted(entry)}
    roots = {}
    for entry in found:
        if id(entry) in kept:
            owner, _, controller, _ = entry
            roots.setdefault(owner, set()).update(CONTROLLER_HELPERS.get(controller.get('fsm'), ()))
    heavy_sentries = {owner for owner, _, controller, _ in found
                      if owner in roots and controller.get('fsm') == 'Ruins Sentry Fat'}
    helpers = {id(entry) for entry in found if entry[0] in roots and (
        takes_direction(entry[2]) or
        (entry[0] in heavy_sentries and entry[2].get('fsm') == 'Shift Based On Hero Pos'))}

    def below_root(go):
        go = parent.get(go, 0)
        for _ in range(64):
            if not go:
                return False
            if go in roots:
                return True
            go = parent.get(go, 0)
        return False
    return [entry for entry in found if not under(entry[0]) or id(entry) in kept or below_root(entry[0]) or
            id(entry) in helpers or
            (entry[0] in roots and (takes_direction(entry[2]) or entry[2].get('fsm') in roots[entry[0]]))]


def keep(entry, native, scene=None):
    """True for a (go, name, fsm, source) table entry the game runs on a natively run enemy."""
    owner, _, fsm, _ = entry
    name = fsm.get('fsm')
    if scene in NATIVE_ROOMS:
        # The Roller has no native code left (shared body, 2026-12-15): without its FSM it only stood there.
        return owner in native and (name == 'Roller' or (owner == 933 and name == 'Zombie Swipe'))
    # Every FSM of the enemy stays unless the native adapter replaces it. FSM_RUN alone is not the whole list:
    # Grub Mimic, Zombie Spider Chase and Centipede Attack Decision are in no kind's list and were lost with it.
    return owner in native and (name in FSM_RUN or name not in FSM_DENY)
