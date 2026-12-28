# Changes since the last public release

Last public release: **v0.3.2-experimental** (public commit 87b125b, 2026-12-11).
One row per player-visible change, added when it is merged into main. Source for the next release notes.
Columns: date merged, area, change, what was checked, public commit.

## Gameplay and enemies

| Date | Area | Change | Checked | Public |
|---|---|---|---|---|
| 12-11..12-12 | False Knight | Runs its original FSM: barrels fall and break, floor rubble and floor break, stun with head/body, armour HP reset, title card, camera shakes, shockwave hurts | full replays vs original, PSP-1000 heap | 1c237b1 |
| 12-12 | Enemies | FSM enemies flash on hits and show nail-impact streaks like the original | captures vs original | 1c237b1 |
| 12-12 | Arenas | Authored battle gates kept unless an FSM boss owns the arena | host gate | 1c237b1 |
| 12-13 | Greenpath | Falling blocks damage enemies | host | 35cc753 |
| 12-13 | Pooled objects | Nested spawns (spore bomb gas) get their own pooled copies | host gate | 0874d02 |
| 12-13 | Rooms | More original FSM actions and component lifecycles | host gate | cbed229 |
| 12-14 | Fixes | Falling stalactites hit enemies; gated Grimm flame hidden; departed Cornifer note shows Read | host | f1f1daa |
| 12-14 | Rooms | Five more rooms load their FSMs; FSM-only prefabs keep pool copies | host gate | ab755e4 |
| 12-14 | Rooms | Objects keep their authored mirroring (signed scale): Crossroads_10 facing mismatches 1,296 -> 0 | trace vs original | 4ab444b |
| 12-14 | Enemies | Hornhead, Wandering and Bully run their original FSMs; body-contact recoil direction fixed | entry-aligned pairs vs original | 2f232a9 |
| 12-15 | Dirtmouth | NPCs run their original room FSMs again: shown or hidden by save progress (Elderbug on first visit; Bretta, Zote after rescue), dialogue art exported, shops buy | captures vs original | b9914de |
| 12-15 | Greenpath | Room actors play their authored default animations, so Hornet appears in Greenpath as in the original | captures vs original | 719121f |
| 12-15 | Performance | Sprite drawing writes fewer vertices: King's Pass route late frames 152 -> 136 (PSP-3000, both A/B orders) | PSP A/B | a771525 |
| 12-15 | Memory | The startup clock probe no longer keeps a 1 MiB buffer for the whole game: 1 MiB more heap for texture pages on every model | boot check, granted heap 16,318,464 -> 17,367,040 B on PSP-1000 | d3f861f |
| 12-15 | Performance | Free texture slots are filled with the pages the current room uses: no memory-stick reads during the King's Pass route (late frames 69 -> 63, 75 -> 62) | PSP A/B | 8d9efad |
| 12-15 | Performance | HUD reused when unchanged, mask drawn as direct vertex pairs: King's Pass route late frames 103 -> 76 (PSP-3000, both A/B orders) | PSP A/B | 003f32b |
| 12-15 | Forgotten Crossroads | Snail Shaman art is exported even when the builder has no JSON dump of the room objects, so the Shaman appears | capture vs original | 1405a24 |
| 12-16 | Enemies | Hoppers and the Slash Spider wake when the Knight enters their original Wake Region, so they move again | host tests, PPSSPP boots | 3959332f7 |
| 12-16 | Performance | Faster wall/floor contact solving and cached bounds of moving room sprites: King's Pass route late frames 91 -> 53, 81 -> 57 (PSP-1000, both A/B orders) | PSP A/B | 47ffc8952 |
| 12-14 | Rooms | Spawn pool sizes come from each room's FSMs (43 rooms changed; pool drops in 11 rooms gone) | host gate, PSP-1000 survey | 20eecac |
| 12-14 | Combat | Nail hits resolve before enemy body damage, as in the original | trace pairs vs original | 896eddc |
| 12-15 | Enemies | Enemies start their FSMs when the camera region reaches them (original activator), 61 rooms | PSP-1000 survey of all 61 rooms | ada65ea |
| 12-15 | Breakables | Moving debris is drawn where its rigid body is (pieces no longer float) | host regression | ada65ea |
| 12-14 | Speed | King's Pass on PSP-1000: page regroup, particle sorting/motion, transparent-record skip, direct projection | PSP-1000 A/B pairs | e397786 |
| 12-14 | Dirtmouth | Townsfolk art and entry conditions restored; Jiji talks through the room FSM | PSP-1000 replay | e07a8a1 |
| 12-14 | Steel Soul | Route leads to Jinn | replay | e07a8a1 |
| 12-14 | Centipedes | Damage volume moves with the head; BigBouncer gives the high pogo | host | e07a8a1 |
| 12-14 | Rooms | Zero authored scale accepted: 15 rooms (Greenpath, Fungal Wastes, Crystal Peak, City of Tears) load their FSMs again (regression from the signed-scale tables, never released) | host checks on all 15 | 7a7eb5f |
| 12-14 | Sound | Room-entry sounds no longer replay from the previous room (Tutorial contact, cocoon, Great Door cues): user bugs #39/#45; 28 cue starts over 5 transitions, 0 unexplained | PSP-1000 replays | 5a38cc5 |
| 12-14 | Sound | Sounds that room FSMs play through AudioSource work again; impact sounds kept when shop stock follows | host | 5a38cc5 |
| 12-14 | Effects | Authored hit effects exported for rooms without room FSMs (user bug #37 exporter part) | PSP-1000 replay | 5a38cc5 |
| 12-14 | Enemies | Husk bodies use their authored per-frame colliders | host | 5a38cc5 |
| 12-14 | Spawns | Fresh prefab tables: all 9 dropped spawns in Crossroads_ShamanTemple, Fungus2_08, Fungus2_11 restored | host | 5a38cc5 |

| 2026-12-16 | Enemies | Leaping husks run their original FSM (c28c419) | host tests, both boots |  |
| 12-23 | Hornet (Kingdom's Edge) stays on her arena floor instead of falling out of the room at her first jump; enemy colliders resized by their FSM keep their place (Queen's Gardens flyers can be hit again) | 9c5df42b8 |
| 12-23 | Grass Hoppers in Greenpath and Queen's Gardens run their original FSM; Troupe Master Grimm, Hornet (Kingdom's Edge), Flukemarm and four spawners checked on their original FSMs | e9575ead3, 71d689c5b |
| 12-23 | Sly's shop: buying an item works (the room export now keeps every FSM of an object, including inactive menu objects); White Palace rooms get their FSM and enemy tables | d3acc72f6, 2d8acf9aa |
| 12-23 | Hornet (Greenpath) and her Godhome fight run her original FSMs | a42eeffa1 |
| 12-23 | White Palace: Kingsmoulds, Wingmoulds and the palace servants run their original FSMs | 0bde19011 |
| 12-23 | Godhome: Paintmaster Sheo, Great Nailsage Sly and Winged Nosk run their original FSMs and can be defeated; Oro and Mato start on theirs | f79cb8271 |
| 12-23 | Godhome: Oro and Mato can be defeated; FSM-driven bodies land exactly on the floor | a87f5f555 |
| 12-23 | Nightmare King Grimm's room keeps all his original FSMs | 2c013b6f7, 183d0e21e |
| 12-24 | Godhome: Lost Kin, Failed Champion and Broken Vessel can be defeated; Godhome boss rooms start their fights like the original | 5823e8cc4, 8971aa1a2, ce6c26d88 |
| 12-24 | Boss rooms keep all their original boss logic; No Eyes gets her original target points | b33c5fbd1 |
| 12-24 | Bosses with a special death keep counting hits below zero health: the Collector's death sequence plays to the end | a58211eac |
| 12-24 | Hornet in Greenpath fights with her original logic to the end of the fight (her needle comes back); objects switched on and off behave like the original game (logic restarts, pending events dropped) | 58304c2ff |
| 12-24 | Defeated enemies leave their original corpse (Hornet's escape after the Greenpath fight, her defeat flag and the item she drops) | e9c148d4b |
| 12-24 | Colosseum Gold loads again; Fluke Fly Spawner, Gate Mantis, Hatcher and the Godhome Uumuu fight on their original FSMs; bosses keep their authored placement | 90c8a916b |
| 12-24 | Pale Lurker, Zote (Godhome and the dream fight), Zote's crew, Zotelings and Fat Flukes on their original FSMs; Nightmare King Grimm and Absolute Radiance end by their original sequences; Colosseum arenas draw correctly again | 1a00ec6cf |
| 12-24 | Fixed a possible crash when moving between rooms (stale FSM state from the previous room) | 1b76556e2 |
| 12-24 | Mantis Lords in Godhome (third lord) and FSM-driven enemies take damage and die through their original HealthManager events | 4c0e9ac24 |
| 12-24 | Area titles follow the original map zones (Queen's Gardens rooms no longer show FOG CANYON); vine platforms over acid stop at the acid surface; FSM-activated child objects are kept in the room data | 027a86f27 |
| 12-24 | FSM-driven enemies take gravity and body type from their original Rigidbody2D (Zote's turrets and thwomps no longer special-cased); new kinds: Fat Fluke, Ordeal Zotelings, Pale Lurker, Zote | d98702b15 |
| 12-24 | The last missing original FSM actions found in the room census are implemented; activating or removing objects during an FSM step no longer risks a crash; dead enemies are no longer revived by room FSMs | 17658c851 |
| 12-24 | Switching an object on or off reaches every FSM on it, not only the first | 57606a71a |
| 12-24 | Original FSM actions that leave 'activate' unset now enable as in the game: the Pure Vessel's hitbox is on through the fight instead of 12% of the time | 4b40be4d9 |
| 12-24 | More enemy kinds run on their original FSMs with shared bodies; kinematic bodies follow their FSM motion and HP stays in sync with the game's health | 6b880d486 |
| 12-24 | Boss rooms keep their authored renderers that start hidden (shown later by the FSM), FindGameObject finds them, and unsupported blend materials are left out instead of drawing as solid quads (Dung Defender's green rectangle) | 6818a0aeb |
| 12-24 | The seven dream warriors (Gorb, Galien, Elder Hu, Markoth, Marmu, No Eyes, Xero) run their original FSMs, in the overworld and in Godhome; Godhome fights end through the original boss-scene transition | 0609c7dbc |

## Performance

The first two rows were measured on the experimental build that also had the texture page regrouping, so their late-frame counts are lower than main alone would give.

| Date | Change | Measured | Public |
|---|---|---|---|
| 12-14 | Contacts skip terrain edges beyond the contact radius | PSP-3000 King's Pass route, late frames 238 -> 177 | 1845f54 |
| 12-14 | Continuous collision skips edges outside the swept box | late frames 177 -> 140 | 7f0e7e1 |
| 12-14 | Hero particle decay hoisted, far rock contacts culled, idle cocoon effects skipped | stock clock, late frames 112 -> 97 | 088e475 |
| 12-14 | Decor particles without a collider skip the terrain-move queue | stock pair 121 -> 98 | 1fb61db |
| 12-14 | PSP-1000: texture pool kept across a menu reload (user bug #46) | PPSSPP PSP-1000: page loads on the second visit 26,529 -> 15, overflow frames 600 -> 0; hardware check pending | 10b575e |

Outside King's Pass (PSP-3000 at the 400 MHz card setting, v032 with vs without the merged optimisations, same 960 frames): Crossroads simulation 4.77 -> 4.57 ms, Greenpath 5.19 -> 4.58 ms; late frames unchanged at 8 of 959 (page loads and the room change).
| 12-14 | Builder regroups room sprite pages by draw order (all rooms) | PSP-1000 stock, King's Pass: late frames 166 -> 83 of 3302, page loads 14 -> 9, same play | 11f494f |
| 12-14 | Free-flying decor particles integrate in scalars (bit-identical) | PSP-1000 stock: late 83 -> 70 and 82 -> 79; route work -0.37 ms | 11f494f |
| 12-14 | Resting Great Door shards skip the terrain queue | King's Pass end: decor 2.19 -> 1.87 ms | see git |
| 12-14 | Room focal length computed once instead of per draw | card clock: -1.12 ms in the heaviest window, -0.40 ms over the route; late 3 -> 2 | see git |
| 12-19 | Renderer skips repeated triangle vertex-format commands (5,474 fewer GE commands on the route) | PSP-1000 A-B-B-A, late frames 11/12 -> 10/9 | - |

Room entry now reads the region-title pages and each enemy's first page before the room starts (12-14): in the Crossroads/Greenpath walks in-room page stalls 6 -> 0 and late frames 8 -> 2 of 959; the room change takes about 0.2 s longer.

Not in main yet: texture page regrouping by draw order (King's Pass experiment, late frames 412 -> 296); planned as an off-by-default converter option.
- Check bot: a target with no floor beside it is skipped instead of placing the hero in the air (the Colosseum Gold Lobster waits outside the arena).
- Snail Shaman: his Dream Nail line no longer opens when walking past him; the Vengeful Spirit board shows above the black screen; after the spell the Knight stands on the temple floor instead of falling out of the room (HeroController.FindGroundPoint). Ability boards name the PSP buttons.

## Builder

| Date | Change | Public |
|---|---|---|
| 12-11 | Colab downloads the v0.3.2-experimental Linux builder; re-running setup cells keeps finished steps | c16a258, e36e685 |
| 12-12 | Faster room preparation; room object tables | d29b6dc |
| 12-23 | Linux builds no longer fail on four rooms (Colosseum of Fools trials, two Kingdom's Edge rooms): FSM template reference lists are read from the original files | 6e1bd43a5 |
| 12-23 | Clean builds: the builder declares the enemy kind folder and the room-visual game inputs, so a fresh build no longer stops at 93 rooms | d720f45a2 |
| 12-24 | The PSP menu shows an icon and background (logo, the Knight) and the title HKPSP, made by the builder from your own game files | 29eed927b |

## User bugs

| Bug | State |
|---|---|
| #46 slowdown on PSP-1000 after returning to the menu | fixed in main (10b575e); confirm on a PSP-1000 |
| #39 / #45 sound on room entry | fixed in main (5a38cc5): stale Tutorial cues; check on the PSP |
| #11 camera when looking up/down | fixed in main (2d24ad4): original 0.85 s look delay in both directions, camera locks respected; check on the PSP |
| #49 Greenpath falling blocks keep their vine | fixed in main (2d24ad4): every falling platform drops its vine (8/8) |
| #51 Geo counter hidden at 0 Geo | fixed in main (2d24ad4) |
| #40 / #42 Hoppers and Slash Spiders stand still | fixed in main (31df775): every-frame bool tests run every frame as in the original, for all FSMs |
| #10 Cornifer note prompt | fixed in main (31df775): NPC and sign prompts come from their own labels |
| #48 Hornet missing in Greenpath | fixed in main (6f89fdf): exporter rule for every self-animating FSM object, no room list |
| #47 | needs the room and direction from the user |
| #8, #9, #12, #13, #37 | queued as one batch after the shared damage-timing fix |
| 12-24 | Builds on machines without a sound device (WSL, Colab) no longer fail while decoding audio; dream rooms find the player's AssetRipper | 128283f91 |
| 12-24 | Clean builds: four enemy kinds (Mega Fat Bee, Gruz Mother, Zombie Guard, Broken Vessel) named a wrong animation library; every kind is now checked against the game files | 4a61a0051 |
| 12-24 | Clean builds: room conversion no longer splits textures past the runtime sprite/draw limit (Mantis Village stopped the package) | 583bc1e27 |

## Open, found by checks (not fixed yet)

- Hero takes damage 2 updates late and the hit-freeze ends 1 update late vs the original (shared cause, all enemies).
- Spawn pools: 11 failures left (2 rooms miss Spitter Shot R copies, 9 rooms have no free copy).
- Grimm troupe torch flames now appear and disappear with their spawner (#17).
- Vengeful Spirit and the Knight stay visible during the cast flash (#58).
- Breaking walls and breakables shows the original dust clouds in front of the scenery (#59).
- The error screen no longer asks for a report.
- Husk Guards run their original FSM; enemies on the shared FSM body take nail recoil like the original.
- Faster Knight and global FSM updates: fewer late frames on the King's Pass route on PSP-1000.
- Room audio regions from the original: music and environment (footstep/ambience) regions switch by position in every room that has them (#45, #13).
- Fewer display-list submits per frame: fewer late frames on PSP-1000.
- Room FSM audio actions finished (delays, clip changes, run/turn sounds), pooled breakable effects and contacts, centipede dust and audio, player-build FSM owner fixes (recovered work).
- No loud sound on room transitions: outgoing scene effects stop before the room loads (#39).
- Background drawn in the same grouped submit: fewer late frames on PSP-1000.
- Two display-list submits per frame instead of five: fewer late frames on PSP-1000.
- The last frame before a save is shown on time (no long final frame on PSP-1000).
- Visual fixes: wall brightness under FSM-moved parents (#53), in-room colour grade changes (#54), renderers hidden with their inactive FSM parent (#17), caster spell launch clips (#58), hit dust at breakable origins (#59).
- Caster Blast: the launch flash has the original size again, and both spell lights are back (#58).
- Rooms entered from a save that had not shown the opening (shop and others) no longer draw black under the HUD (#61).
- Crossroads_18 and other rooms with ambient-lit pieces no longer draw a near-black left half (#60).
- Rooms with tiled scenery (Abyss_10, Ruins_Bathhouse, Waterways_04 and 18 more): tiled pieces are drawn with the exact clipping and texture coordinates.
- Bosses start with the health the original gives them (some boss fights started at 1 HP).
- World objects (lifts, levers, walls, Town objects, geo rocks) run on their original FSMs; nail and spell hits reach them.
- Hits on bosses and enemies driven by their original FSM reach the FSM's own health, so its death states run.
- Room_Wyrm and Room_spider_small load again (ambient particles bound to the right bank).
- Room FSMs take and charge soul (TakeMP, SetMPCharge) and flip sprites like the original; geo rocks give their reward.
- Shop purchases on the original shop FSM take geo and give the item; room FSMs keep values other FSMs set before they start; the Dream Nail FSM enters the dream room.
- Soul Master and Broken Vessel have their original FSM rows ready; they switch on when their animation banks ship.
- Hollow Knight, Hive Knight and the enemies their arenas share now run their original FSMs (fights work; the chained Hollow Knight still lacks its mask on screen).
- Group C enemy FSM fixes (shared FSM body admission for generic prefabs); no visible change in the checks.
- Ghost warriors and Mega Moss Charger fights run on their original FSMs (Dream Attack listener).
- Enemies that leave and come back reuse their slot correctly (save-gated spawns).
- Vengefly King and God Tamer arenas: bosses bind to their original FSM rows with their original health (Vengefly King 55, God Tamer 450/600).
- Boss arenas that load as separate scenes now spawn their boss: Flukemarm, Soul Master (both phases), Broken Vessel and Grey Prince Zote fight on their original FSMs.
- Enemies on their FSM: decorative grass hoppers are no longer counted as enemies; the Hopper and the Mage Balloon get their original FSM bodies back.
- Bosses on their FSM: the Hollow Knight starts with its full health and can be defeated (it was stuck at 1 HP).
- Bosses on their FSM: the Colosseum's Mega Fat Bee and the Colosseum wave bosses run their original FSM rows.
- Bosses on their FSM: the Crystal Guardian and the Enraged Guardian (after the Crystal Guardian is defeated) run their original FSM; Hornet's second fight, the Traitor Lord and the Collector are admitted on theirs.
- Dream bosses: Failed Champion and Soul Tyrant are admitted on their original FSM with their authored health (rooms without a room FSM table now load the room's health table).
- Test bot: the autofight target timer no longer runs during boss intros (both Hornet fights are now fought to the end).
- Bosses on their FSM: a nail hit on a table-owned boss now sends the FSM its damage notification before the zero-HP check (the Collector's fight can end).
- Player builder: cached Unity reference manifests in route dependency discovery (-40% on a warm route step) and a faster room-fill child scan (fill dry run 209 s -> 98 s); output byte-identical.
- Player builder: isolated gate room staging (Mantis) 41.5 s -> 33.0 s, byte-identical.
- Enemies on their FSM: 11 more kinds (Grub Mimics, Zombie Spiders, Spider Flyer, Shade Sibling, Gorgeous Husk, Mossman Shaker, Great Shield Zombie bottom); the FSM kind registry is one line per kind and keyed by name, so new kinds no longer shift other kinds' banks.
- Builder: room fill runs rooms in parallel (two-core sample 9.8 s -> 5.3 s, same bytes); terrain regeneration gets its own lane so converters no longer queue behind it.
- Autofight check: the bot targets only what the game marks hittable (alive, hp>0, collider on, not invincible), including parts of a live enemy; failures are classed (never hit / no damage / zero hp alive / stopped losing / time-out) instead of bot rules per boss.
- Builder: one AssetRipper session exports two room batches (four-room sample 71 s -> 41 s on two cores, packaged rooms byte-identical, peak 1.85 GB per session).
- Grimm's tent: the additive boss scene's health table is exported, so Grimm appears and takes damage (death still open).
- Builder: rooms are packed as soon as AssetRipper finishes each one, overlapping the next exports (two-core sample 158 s -> 111 s, same bytes).
- FSM health events: a body crossing zero HP sends ZERO HP once, not on every later hit.
- Autofight check: with nothing to hit, the bot accepts an authored boss challenge prompt (Challenge Start) like a player.
- Checks: host FSM state trace (HKPSP_FSM_TRACE) and tools/psp/fsm_trace_diff.py report the first state where a boss's FSM leaves the original's path.
- Builder: room-prefab FSM template host fallback fixes four Colab-build failures; focused exporter test, host build, PSP build, and normal/PSP-1000 boot checks pass.
- Bosses: room-FSM bosses backed by the health table are admitted as scene enemies (Dung Defender, Watcher Knights, Uumuu, Mantis Lords appear); a missing optional FSM bank no longer aborts the room.
- FSM: fsm-bosses-dream 087a6fcb7 merged after gate fsm-bosses-dream-20261221-1957 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-e f8b742c87 merged after gate fsm-bosses-e-20261221-2022 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-b 11118a953 merged after gate fsm-bosses-b-20261221-2032 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies deca3e841 merged after gate fsm-enemies-20261221-2041 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies 9863a77b0 merged after gate fsm-enemies-20261221-2051 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-b 490a55500 merged after gate fsm-bosses-b-20261221-2106 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-dream 75d4bf0ee merged after gate fsm-bosses-dream-20261221-2113 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-b 76ec544d2 merged after gate fsm-bosses-b-20261221-2133 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies 85b5d0944 merged after gate fsm-enemies-20261221-2141 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies aaa2fc089 merged after gate fsm-enemies-20261221-2207 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: world-fsm-services 78d0f0fd8 merged after gate world-fsm-services-20261221-2212 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies f413057c1 merged after gate fsm-enemies-20261221-2233 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-boss-data 5865567ed merged after gate fsm-boss-data-20261221-2249 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies eae0b7a0e merged after gate fsm-enemies-20261221-2259 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-e 9c21b5fb1 merged after gate fsm-bosses-e-20261221-2318 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-e f5e303efc merged after gate fsm-bosses-e-20261221-2343 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies 0a0105d3e merged after gate fsm-enemies-20261221-2349 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-e ac7e8e642 merged after gate fsm-bosses-e-20261222-0009 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-e 060265fca merged after gate fsm-bosses-e-20261222-0029 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies 4b4fef655 merged after gate fsm-enemies-20261222-0040 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-e b126a20a0 merged after gate fsm-bosses-e-20261222-0050 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies 39ec0cc27 merged after gate fsm-enemies-20261222-0106 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-e 525d3a18d merged after gate fsm-bosses-e-20261222-0115 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-boss-data b293bd813 merged after gate fsm-boss-data-20261222-0158 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- Player builder: the Linux bundle ships tex3ds (Watcher, Broken Vessel, Monomon art), the map room export and four FSM template rooms build on a clean input
- Admit Mega Zombie Beam Miner as the shared Beam Miner prefab so Crystal Guardian owner 3638 reaches its authored death path.
- Restore authored False Knight FSM-body admission so Crossroads_10 owner 9294 reaches Death Land, Death Anim Start, and Cough.
- FSM: fsm-bosses-e a9a58877f merged after gate fsm-bosses-e-20261222-0653 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies 984382e5e merged after gate fsm-enemies-20261222-0655 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-b 6abc4d687 merged after gate fsm-bosses-b-20261222-0904 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-dream b34ca0cec merged after gate fsm-bosses-dream-20261222-1020 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- Autofight check: with nothing hittable for 900 steps, the bot walks into an authored hero trigger an FSM waits on (the Failed Champion's dream arena starts); full run: 146 -> 146 killed kinds, nothing lost.
- FSM: fsm-enemies 9fe943084 merged after gate fsm-enemies-20261222-1206 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-dream fee5527ed merged after gate fsm-bosses-dream-20261222-1303 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-b 244fea4b6 merged after gate fsm-bosses-b-20261222-1402 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- Autofight check stays in the room (pit gates send the hero back to its floor; side entries step inward): Vengefly King's room and the Colosseum trials now fight; full run 146 -> 149 killed kinds, nothing lost. Render state clears snapshots in place (26 KB PSP static data back; PSP-1000 heap back to 17 301 504).
- Autofight check: an invincible body whose FSM takes a nail hit in its current state is a target (Failed Champion's armour while Opened): 360 -> 205 in 30000 steps instead of 300; full run unchanged (149 kinds, nothing lost).
- Data: scene-lighting.bin is staged for _boss rooms and the 20 Godhome warrior-dream rooms (fsm-boss-data 3e06253eb, merged with the boss lighting fallback).
- Mechanics check tool: act=<object>,<button> survey step + tools/psp/mechanics_act.py stand at an object and use it (attack, up/confirm, dream nail) with an FSM trace; host only.
- Autofight check: next to a hovering target (Vengefly King) the hero is put back every 12 steps while airborne below it and not hitting it; Gruz Mother is hit 15 times instead of once in 8000 steps; Vengefly King dies with its real 55 HP on the regenerated room data.
- FSM: fsm-bosses-e 12dd1c668 merged after gate fsm-bosses-e-20261222-1546 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM BoolTest sends its event on entering the state and every frame, as in the original (it fired only on a change before); Radiance can now reach its ascend phase.
- FSM: fsm-bosses-e e5e2a1823 merged after gate fsm-bosses-e-20261222-1608 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies 453facdd6 merged after gate fsm-enemies-20261222-1556 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-b bfe7889f1 merged after gate fsm-bosses-b-20261222-1742 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM runtime: bool fields stored as 0/1 are read as numbers, and SetPosition moves to its vector; the Radiance arena platforms get their colliders, the Challenge prompt can be accepted and the Radiance fight starts (she still cannot be hit: her body does not follow her teleports yet).
- FSM: fsm-bosses-dream 01c6db4fd merged after gate fsm-bosses-dream-20261222-1900 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- Mechanics check: the act runner drops the hero onto an inspect region from above instead of into the floor; 18 of 20 pickups that read as broken reach the inspect (Deepnest_26b item is fine in the game).
- FSM: fsm-bosses-b 1a929cd7f merged after gate fsm-bosses-b-20261222-2052 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-enemies 0a1723d0e merged after gate fsm-enemies-20261222-2146 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: iTweenFadeTo sends its finishEvent (Radiance fight: the hero regains control after the intro and the boss takes damage); Radiance, Nightmare Grimm and Broken Vessel run as FSM bodies.
- FSM: fsm-bosses-b cac88620d merged after gate fsm-bosses-b-20261222-2257 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-boss-data 703d4765c merged after gate fsm-boss-data-20261223-0811 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: Colosseum Lancer death bridge (special-death FSM bodies admitted while pending), Soul Master phase 1 dies on its FSM, phase 2 FSM on its native body.
- FSM: fsm-bosses-dream f23cb5c84 merged after gate fsm-bosses-dream-20261223-1001 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-dream 715835b48 merged after gate fsm-bosses-dream-20261223-1046 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-e ee2b85e79 merged by the orchestrator (gate 1403 lost only fake or late kills: Soul Master never left Sleep on main, Mantis Flyer Children disappear after the Lords, Lost Kin dies after 8000 steps with 240 real hits, third Grub Mimic needs a longer run; boot normal + PSP-1000): Radiance hit again, SendMessage SetActive is a no-op as in Unity (Lost Kin no longer switches itself off at its roar), bot skips triggers at room gates (Grub Mimics freed).
- FSM: mechanics-check ddfcac6ff merged after gate mechanics-check-20261223-1541 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- FSM: fsm-bosses-e 890015165 merged after gate fsm-bosses-e-20261223-1602 (gate PASS, nothing lost, boot normal + PSP-1000); look not yet compared with the original.
- Crystal Peak rooms with flipping platforms (Mines_17, Mines_29, Mines_31, Mines_35) load again: the platform sound table accepts positional hit sounds.
- Room FSM export stops with an error when the checkout has no FSM templates, instead of dropping NPC talk, benches and geo rocks from the room.
- Automatic fight check: the bot strikes the warrior grave instead of an NPC's dream line, so Gorb wakes, fights and dies; a boss switched off by the killing hit counts as dead (Brooding Mawlek).
- Town, Gruz Mother's room (Crossroads_04) and Broken Vessel's room (Abyss_19) load with complete room data; Gruz Mother's artwork is packaged under the name the game reads.
- Every enemy that runs its original FSM has its body attached to it: in 130 checked rooms 302 of 678 enemies had a body that did not follow its logic, now 20. Brooding Mawlek is visible, wakes and fights.
- Gates open after a boss without a room battle object dies (Hornet in Greenpath, Brooding Mawlek): stand-in until boss corpses are exported.
- Enemies without an exported collider box (jellyfish, plant traps) take nail hits.
- Automatic fight check: the save has the lantern for warrior ghosts; enemies shielded from one side are targets.
- FSM: fsm-bridge-gaps fbc7d978b merged: hero, spell, soul and GameManager calls of the original FSMs reach the game (one handler per call).
- FSM: fsm-dream-bosses bfcec87d2 merged: boss corpses run their own FSMs and Godhome fights end through the scene's own boss list (needs regenerated health tables; older tables keep the previous ending). Fight check over 390 rooms: nothing lost, 22 owners gained; boot normal + PSP-1000.
- A nail hit an enemy blocks reaches its FSM (BLOCKED HIT; listeners in 55 rooms): the sleeping Crystal Guardian wakes when struck, shielded enemies start their counters.
- Crystal Guardian, the Menderbug and the Husk Guard have no Walker component in the original: the sleeping Guardian no longer walks about the room.
- An endless loop in a room FSM stops that FSM, not the game (Hive Knight's room when the hero arrives inside both ranges of Vespa's ghost).
- Automatic fight check: when nothing was hit for 900 steps the bot walks into an authored trigger (sleeping Gruz Mother), an enemy's own triggers first; HKPSP_AUTOFIGHT_DEBUG=1 prints why an owner is no target. 390 rooms: 25 owners gained, 2 lost (out of the bot's reach / draw-list check).
- Enemy bodies on room FSMs take contact damage and recoil (speed, duration, freeze, no upward recoil) from their own DamageHero and Recoil components.
- A body whose FSM switches gravity on collides with the terrain; the exporter writes the Rigidbody data of every enemy with health, and room FSMs find the original objects by name. The new data takes effect when a room is exported again.
- An enemy body without a DamageHero component no longer hurts the hero; a child hit box with its own DamageHero does, while its collider is on.
- Fight check: HKPSP_AUTOFIGHT_STOP_HIT=N[:owner] ends a run at that hit (a picture with the boss in view); the quad check names the first difference, HKPSP_QUAD_CHECK=warn goes on. Known: 30 rooms draw a few sprites differently from the full scan after a long fight.
- A boss scene loaded on top of a room starts with the objects its level has switched on, not with all of them: in the Soul Sanctum the fake Desolate Dive scene no longer plays on entry and takes the controls away; Soul Master can be fought through both phases.
- Player build: the Crossroads rooms wait for the enemy art they read (19 rooms could fail in a clean build).
- Objects moved by a script take their children with them, and objects a script creates are found when they live in the script's own file: Gruz Mother's body now bursts and releases her seven flies.
- Loading a save no longer stops with E-1781 "Invalid HPA1: audio-HeroWalk.pcm" when the sound pack was built before that sound existed: the game takes the separate file beside the pack.
- Calls the scripts make into the game that were ignored until now (hero animation on and off, registered events, animation pause and others) are carried out; a clip a script plays on the hero is shown.
- Room export: every script of an enemy stays in the room table unless the game's own code replaces it. Since 12-24 only scripts named in a list stayed, so a new export would have switched off Grub Mimics, the infested Zombie Spiders of Deepnest and parts of the Dirtcarver. The released data is not affected.
- Automatic fight check: listeners that lead to another room are not dream-nailed (the check left the room). 390 rooms: 1542 enemies die instead of 1514, none lost (Abyss siblings, Spider Town).
- Automatic check: an object a script moved off the screen no longer stops the picture comparison ("GE scene admission changed", six rooms).
- Walking enemies and other objects with a physics body are drawn where they are: the list of art that follows a body was built after the renderer had sorted its fixed art, so in 27 rooms such sprites could stay at their old place or vanish. 390 rooms: no picture difference left. HKPSP_STATIC_MOVES=1 (host) names any fixed sprite that changes.
- Room export: equal parts of a room's scripts (parameters, transitions, action lists, states) are stored once; the format is the same. The tables of 462 rooms take 22 MB instead of 54, Colosseum Gold 0.32 MB instead of 2.24: the enemies from the cages of all three trials fit the table limit and the PSP-1000's memory. 390 rooms: fights and pictures unchanged.
- Bosses whose hit areas are separate child objects take nail hits: the Hollow Knight (Black Egg Temple) and the Pure Vessel (Godhome) could hardly be hurt; both now die in the automatic check.
- Automatic fight check: strikes switches that only a nail hit opens (the Hollow Knight's chains), and no longer dream-nails targets above a pit. 390 rooms: 1552 enemies die instead of 1548; one Grub Mimic (Deepnest_36) is no longer reached by the check.
- Enemies switched on together with their parent object get their body: 28 enemies that never appeared now do (Giant Hoppers and Hoppers in Kingdom's Edge, a Garden Zombie and Mantis in Fungus3_10, Mantis Heavy Flyers in Fungus3_40, a sentry in Ruins2_05, sleeping mages of the Trial of the Fool). 390 rooms: 1574 enemies die instead of 1552, none lost.
- PSP-1000: the Trial of the Fool (Room_Colosseum_Gold) no longer runs out of memory with sound. The table that returns pooled objects to their start state keeps only what the room files describe, about half of a live object; every room uses less memory. 390 rooms: enemy results identical.
- Bosses that die in an arena leave their corpse: after the Brooding Mawlek the gates open and the mask shard appears (Crossroads_09; broken only in development, the release package is fine).
- Hornet Sentinel (Deepnest_East_Hornet): after the fight she stays, talks, leaves and the gates open; before, the Knight stayed locked in. Children of a moving level object move with it (her talk area), and a boss scene that holds its corpse itself uses it when the room data has no corpse link.
- Dreams are regular scenes for the bosses' own logic, not Godhome fights: the White Defender sleeps until the Knight enters, and his dream ends after the fight. Quirrel in Uumuu's room can no longer be hurt.
- Arena exits after three more bosses: Traitor Lord (Fungus3_23) and Nosk (Deepnest_32) wait for BOSS DEATH from a corpse the room data lacks, and the Enraged Guardian (Mines_32) lost its KILLED target because its HealthManager also names a battle scene, and its kill counter started at 0 instead of 2. All three gates now open, also with existing room data.
- Colosseum of Fools: enemies come out of their cages, fight, die and end their wave. An enemy created from a pooled copy gets its body, health and wave link when it is activated and frees the copy when it dies; ten Colosseum enemies got their own bodies. In the host check the Trial of the Warrior runs to its end, the Trial of the Conqueror to wave 20 after 33 others, the Trial of the Fool through all 50 waves to the final fight. Needs new room data (health rows, ten animation banks), not yet in the shared data, and a PSP-1000 memory pass.
- Builder: room art no longer fails with 'parent_of' in rooms where an FSM switches on an inactive sprite (58 rooms in a clean build).
- Room FSMs: SetDarkness and SetWieldingLantern are answered (139 rooms send SetDarkness). In the game they only write a flag nothing reads, so the lantern light does not change.
- Builder: sprites with a material the converter does not know (tk2d atlas, swaying cords and rags) are drawn again; since 24 December they were left out of 70 rooms (1100 sprites), and seven rooms failed because of it.
- PSP: the game no longer stops for ever when a calculation leaves the float range. The console's FPU traps were on in every thread; picking up Vengeful Spirit hit one (a ground ray of unlimited length). The PC and the emulator never trap, so no check saw it.
- Performance: Room objects: the fields every walk reads share a cache line; FSM actions are found by number, not by name. Checked: same FSM trace in five rooms, PSP-1000 route.
- Performance: Picture pages also use the 4 MB beside the heap (given back for sleep): False Knight arena 148 page loads in the fight -> 56, 27.5 -> 28.9 fps outside loads; worm rooms 30 fps (PSP-1000). Checked: PSP-1000 tapes; sleep and wake not tested.
- Performance: Room change: fall setup and enemy lookup linear, page heads and small room files read from one file (room.pack): logic part 3.6 -> 1.4 s and 5.9 -> 2.0 s in two City rooms (PSP-1000). Checked: PSP-1000 tape, same FSM trace.
- Rooms: People, gates and levers have their animation pages again: art of 312 rooms converted with the corrected exporter. Checked: all-room sweep 390 of 390.
- Performance: Room change: the sounds of the new room are loaded with one open and one directory scan, sounds and picture pages both rooms use stay in memory. On a PSP-1000 the sounds took about 6 s of every room change (48 clips). Checked: 9236 clips of 394 room entries equal the old loader; emulator route of five room changes: 35 captures equal, end of the first frame 0.83 s -> 0.08 s after the last layer, 19 to 22 of 28 pages kept. Not yet measured on the console.
- Bosses and rooms: boss weapons and hazards that stand on their own hurt the Knight as in the original (Galien's hammer, Elder Hu's rings, the spiked platforms of Crystal Peak, the spikes of Grimm and the Radiance); their hit areas move with them. Checked: a standing hero under Hu's rings is hit 9 times in 50 s (0 before).
- Spikes and hazards: thorns, cave spikes, roof spikes on lifts, crystals and void tendrils that did nothing in about 60 rooms now hurt the Knight and return them to the last safe place; two overlapping spikes cost one mask, not two. The Radiance's orbs and other pooled shots (Soul Master's orbs, Grimm's fire bats) hurt.
- Room entry: nothing hurts the Knight while they fall in from above or rise from below, as in the original.
- Spikes and acid: the Knight returns to the original's last safe place. Only 37 of the original's 667 places were in the rooms' data; the other 630 (164 rooms) are now read from the original levels when the game is built (tools/psp/hazard_respawns.py).
- Shade gates: solid again. An ordinary dash went through them in 17 of 24 tries; now only the Shade Cloak opens them, as the original's gate script does (8 gates in 7 rooms).
- Builder: a clean build no longer stops at Dirtmouth ("source room atlas exceeds room texture budget"); its people play their own clips.
- Memory: per-room object tables take bits instead of bytes; a PSP-1000 no longer runs out of memory on the way between two Deepnest rooms.
- Sound: voices and machines started by the room logic fade with distance by their own original curve.
- Dirtmouth: its art is cut into fewer pieces, one frame takes less processor time.
- Crystal Guardian: his body leaves the arena after the first fight and the gates open again.
- Glowing Womb arena (Crossroads_22): three of its Aspids give no Geo, as in the original.
- Hot springs: standing in the water restores SOUL and masks again (whole-number script arguments were read as 0).
- Safe places: after a side entrance the room's own marker is kept, as in the original, instead of the spot where the Knight stopped.
- Spikes: 139 more in 22 rooms (turned boxes, solid and self-crossing outlines; Abyss, Deepnest, Fungal Wastes, Crystal Peak, White Palace) hurt with their real outline.
- Shots: a thrown object whose own logic waits for the ground now flies until it really touches it. Soul Master's and Soul Tyrant's orbs chase the Knight and hurt; before, they burst in the air two steps after they were thrown.
- Rooms: objects that listen for another object's event as set up in the original levels (EventRegister) now receive it: 58 objects, among them the City of Tears lifts, the Colosseum cage, the bees of the Hive Knight.
- Benches: the first charm hint no longer closes itself; before, the hero sat on the bench for ever.
- Enemies: the Aspids of the Crossroads arena fire again, the Rollers of the Shaman temple roll at the hero again.
- Events: an object that sends an event to "everyone but itself" no longer receives it (excludeSelf of the original).
- Hero: the Knight no longer keeps hovering after Vengeful Spirit was cast; a saved Vengeful Spirit and Mothwing Cloak are always usable after loading.
- Enemies: every Moss Knight of the Greenpath arena wakes up, walks, slashes and shoots; slashes and grass balls hurt.
- Enemies: attacks that wait for an animation frame (Greenpath enemies, flyers, jellyfish, fungoons, Elder Baldur) take their original time and switch on their hit area.
- Enemies: 29 kinds of enemy shots, balls and blasts carry their original damage.
- Enemies: the gas of the Volatile Mosskin and other growing effects grow, and hurt over their whole area.
- Builder: a conversion step that runs out of memory waits and is tried again instead of failing the build at the end.
