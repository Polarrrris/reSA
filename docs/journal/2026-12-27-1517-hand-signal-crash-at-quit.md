# 2026-12-27: The rare crash "while skipping the opening" was a crash at quitting

**Done.**
- `CTaskSimplePlayHandSignalAnim` registers its two hand objects (`REGREF`), as the game's other holders do.
- `CCarCtrl::RemoveDistantCars` no longer reads the flag of a car that it has just deleted.
- The known issue is out of the README.

**Learned.**
- The crash of 2026-12-22 (`CEntity::Remove()` on a destroyed entity, one run in about fifty) had nothing to do with
  the skipping. The report has the player at 0.0 0.0 0.0, which is so only after `CGame::Shutdown` has deleted the player:
  the test skipped the opening, waited 5 s and quit.
- A gang member who does a hand sign wears two extra objects, the hands. The task deletes them in its destructor, but kept
  plain pointers. `CWorld::ShutDown` deletes the world sector by sector, in each one the vehicles, people and objects.
  A hand reaches up to about 1.4 m further west or south than the person's own box. If a sector's border lies between, the
  hand is deleted first, with the earlier sector, and the person's task then calls `CWorld::Remove` on it.
- This is PC's own fault, not the renderer's. It needs a hand sign near a border at the moment of quitting, so it was rare.
  Loading a save or starting a new game deletes the people and leaves the objects, and isn't affected.

**Checked.** Linux x86-64, a test build in which gang members sign all the time and are moved onto a border before the
quit. Before: 5 of 5 quits with a hand in an earlier sector crashed, with the same report as on 2026-12-22
(`MI_MINI_MAGNET+0x1`, player at 0.0 0.0 0.0). After: 4 of 4 quit normally. 12 normal skips and quits: no fault.

**Open.** ASan with freed pool slots marked still shows reads of destroyed objects that did no harm in these runs:
`CCover::Update` (buildings that were streamed out), `CEntity::ResolveReferences`, `~CEntity` with a deleted LOD and
`CWorld::ShutDown`'s list nodes. Not checked: arm64, Windows, macOS.
