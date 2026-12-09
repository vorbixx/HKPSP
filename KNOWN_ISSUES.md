# Known issues

Problems known in the current builds. This list is updated with every change to `main`.
Items fixed on `main` stay under "Fixed in the next build" until a release includes them.

Versions: **v0.2.4** is the latest release; **next** is the current `main` (not released yet).

## Crashes and errors
- **Fungus1_32**: the room stops with "Scene enemies failed (room fsms)". *next* — open.

## Graphics
- **Snail Shaman** is missing or drawn as a plain rectangle; some other animated room objects
  (Sly, Shroom Turrets, some gates) are not animated in five rooms. *next* — being fixed.
- **Background ambience** (insect swarms, dust, smoke) is not drawn in some rooms. *next* — open.
- **Toll gates** (Greenpath, Crystal Peak, the toll before the City of Tears): after paying,
  the gate disappears at once instead of playing its opening animation. *next* — open.

## Enemies
- Some enemies play their spit or shoot animation but nothing comes out
  (Elder Baldur at the Greenpath entrance, Gulka, Mantis Warriors, Soul Twisters, others). *next* — being fixed.

## Performance
- Long loads and stutter on room transitions, most noticeable on PSP-1000
  (for example entering the well in Dirtmouth). *next* — open.

## Not ported yet
- Bosses (False Knight, Broken Vessel, Mantis Lords, Uumuu) do not run the original behaviour logic yet.
- Some original game actions are still simplified (collision shapes, ray checks, some timings).
- Grass does not react to wind.

## Fixed in the next build
- Grey squares instead of leaves, spores and motes in Greenpath, Fungal Wastes, Fog Canyon,
  Queen's Gardens and parts of Deepnest.
- Crash when entering Crossroads_27 on PSP-1000. *(v0.2.4)*
- Cornifer's map prompt reads "Inspect", as in the original. *(v0.2)*
- A save made inside a dream now keeps the room the dream returns to.
- Dark stripes across the background above Cornifer's room (Crossroads_07).
- Toll machines could open two "Insert Geo?" boxes, and the toll gates were invisible
  while still blocking the way. *(v0.2.4)*
