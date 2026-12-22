# Retire the Sanctus supply order room binding

The crafting consolidation removed the `Crafting Quest` special procedure in
95ae9b51d. The `supplyorder` command now uses `do_newcraft`. Older copies of
`lib/world/wld/3.wld` can still request the retired procedure in room 370.
The loader warns about the unknown name and preserves it across ordinary zone saves.

Each site maintains its own world. Merging this patch leaves those files unchanged.
Check the record from `#370` to its terminating `S` and back up the zone before editing.
Proceed only if the room has a `Z` line followed by `Crafting Quest`. Leave other
bindings alone. Choose one of the following methods.

## Running world

Coordinate with zone 3 builders so the save does not publish unrelated work.
Use `redit 370`, choose `Z` and enter `0` to clear the binding. The menu can show
`None` for an unresolved handler even when the file still has the name.
Quit with `Q`, confirm the save and run `redit save 3`. Verify the saved record
against the backup.

## Offline world

With the game and world editors stopped, run these commands from the repository root.

```sh
git apply --check data/room-370/3.wld.patch &&
  git apply data/room-370/3.wld.patch
```

If the check fails, inspect the local record before making any changes. Compare
the result with the backup. Only the two binding lines in room 370 should be gone.
Keep the room terminator, north exit to 368 and neighboring rooms intact.

At the next boot, verify that the room 370 warning is gone and that
`supplyorder list` still works for an eligible crafter.
