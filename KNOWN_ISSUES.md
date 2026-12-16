# Known issues

Problems known in the current builds. This list is updated with every change to `main`.
Items fixed on `main` stay under "Fixed in the next build" until a release includes them.

Versions: **v0.3.2-experimental** is the latest release; **next** is the current `main` (not released yet).

## Crashes and errors
- **Fungus1_32**: the room stops with "Scene enemies failed (room fsms)".
- Loading a save can stop with error E-1781 ("Invalid HPA1: audio-HeroWalk.pcm").

## Graphics
- Pieces of broken objects float instead of falling.
- No worms inside the glass jars.
- No vignette or flash when taking damage or casting a spell.
- No hit effects when the nail strikes an enemy or an object.
- A white ball stays where Vengeful Spirit was cast.
- Light glow and haze are dimmer than in the original.
- Some dark rooms are lighter than in the original.
- One Greenpath room has the wrong colour tint.
- Fungal Wastes: pink mushroom caps are missing from the curved stems.
- One Fungal Wastes room (Fungus2_23) is not drawn.

## Enemies and bosses
- Vengeflies do not tilt while flying.
- In some rooms enemy projectiles, spawned enemies and effects are missing.
- Arena encounters do not work: the doors are already open when entering.
- Volatile Mosskin explodes without a gas cloud.
- The Giant Hopper can fly up off screen and never land.
- Some enemies fall faster than in the original.
- Enemies are not knocked back by nail hits as in the original.

## Sound
- Many sound effects are missing.
- A loud sound, often resembling a spell, plays right after entering a room.
- Unclear sounds play in every room.

## Controls and camera
- Nail recoil and pogo do not fully match the original.

## Performance and loading
- Long loads and stutter on room transitions, most noticeable on PSP-1000 (for example entering the well in Dirtmouth).
- Particle effects cause slowdowns, and the HUD flickers while they do.
- PSP-1000: after quitting to the main menu and loading the save again, the game runs at 15-20 FPS and the memory stick is accessed continuously. Restarting the game from the PSP menu fixes it.

## Not ported yet
- Bosses do not run the original behaviour logic yet, except False Knight on `main` (since 2026-12-12; v0.3.2 still uses the handwritten False Knight).
- Some original game actions are still simplified (collision shapes, ray checks, some timings).

## Fixed in the next build
- The Snail Shaman appears in his temple again.
- After Cornifer leaves his note, the prompt reads "Read".
- Grimm's flame no longer shows in King's Pass before the Grimm Troupe arrives.
- False Knight (v0.3.2, handwritten logic; not yet rechecked on `main`): the attack that brings down falling rocks plays the wrong animation.
- False Knight (v0.3.2, handwritten logic; not yet rechecked on `main`): glitchy hitbox; after a jump he sometimes stays in mid-air.
- False Knight (v0.3.2, handwritten logic; not yet rechecked on `main`): after the fight his armour can still be hit for Soul and stood on.
- Dirtmouth NPCs are drawn again and the shops work (original room logic).
- Falling blocks in Greenpath damage enemies.
- Hoppers stand still instead of hopping.
- Slash Spiders run on the spot.
- Hornet appears in Greenpath again.
- Falling blocks in Greenpath keep their vine after falling.
- The Geo counter shows 0 Geo, as in the original.
