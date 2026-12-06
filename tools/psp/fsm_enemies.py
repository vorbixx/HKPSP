"""Enemy FSMs the game runs instead of leaving them out of the room table.

Enemies listed in scene.bin run natively and their FSMs (and their children's) are left out of room-fsms.bin. An FSM
named here, on the enemy object itself, stays in the table: src/tutorial.cpp (bindFsmEnemies) runs it and the native
actor of the matching kind keeps the body, health, recoil and hero contact (2026-12-06: Crawler, the Crawlid's
Walk / Start L / Start R / Maintain with WalkLeftRight; first one, Crossroads_01 Crawler 1).
"""

# chaser: the Vengefly (Buzzer) Idle / Startle / Chase / Stop FSM (2026-12-06).
# Bouncer Control: the Gruzzer's angle flight and side bonks (2026-12-06).
# Zombie Swipe: the Wandering Husk / Hornhead attack over the native Walker (2026-12-06).
# spitter: the Aspid's Idle / Distance Fly / Fly Back / Fire / Fire Dribble (2026-12-06).
# Fungus Flyer: the Ambloom's Sleep / Wake / Idle / Spit (2026-12-06).
FSM_RUN = {'Crawler', 'chaser', 'Bouncer Control', 'Zombie Swipe', 'spitter', 'Fungus Flyer',
           'Fungoon baby', 'Jellyfish Baby'}  # Fungoon baby: Sleep / Wake / Idle / Bump (2026-12-06)


# Rooms whose enemies stay native: Crossroads_ShamanTemple has no PSP-1000 heap left for them (2026-12-06: the temple
# door route ends in bad_alloc at the RoomIndex build with the temple's enemy FSMs, passes without them).
NATIVE_ROOMS = {'Crossroads_ShamanTemple'}


def keep(entry, native, scene=None):
    """True for a (go, name, fsm, source) table entry the game runs on a natively run enemy."""
    return scene not in NATIVE_ROOMS and entry[0] in native and entry[2].get('fsm') in FSM_RUN
