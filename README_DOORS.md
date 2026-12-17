# Doors and locked doors

Only `doom_port/doom_nano.cpp` changed (the map already had 15 `D` and 6 `L` blocks, 5 keys, 1 exit).

- A closed door is solid and drawn in its own colour (`COL_DOOR`, `COL_LOCKEDDOOR` in `colors.h`).
- Walk into a **D**: it opens.  Walk into an **L**: it opens only if you hold a key, and uses one up (HUD key count goes down).
  Without a key it stays shut (wall-hit sound, nothing else).
- Opened doors stay open (no animation, the block just stops being solid and is no longer drawn). `initializeLevel()` closes them all again for a new game.
- Only the player opens doors. Enemies and fireballs treat a closed door like a wall.
- State: `open_door_x/y[24]` (48 bytes RAM). Cost in the raycaster: one `isClosedDoor()` lookup per door block a ray meets (the list is searched only then).
- Not done: the exit block `X` is still invisible and does nothing; no opening animation.

Test: `tests/doors_test_host.cpp` walks the player into all 21 doors (with/without key), checks an enemy cannot pass, that the render shows the right colour and that opened doors vanish.
