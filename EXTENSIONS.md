# Extension plans

## Original LAN mode

Keep the four original slots and saves separate from any expanded protocol. The [two-PC test](README.md#two-pc-lan-test) connects a pair of virtual Ethernet devices. Verify on two authorized machines, then four. Compare world state on join, simultaneous start, death and respawn, pickup contention, score, level exit, disconnect, late packets, rejoin, host exit and version mismatch. Record delay, lost inputs and divergence. The lobby model is a synthetic test fixture. It sends nothing and implements no cabinet protocol.

## Arena experiment

Start with a separate rules identifier. First trace all assumptions about A through D, including masks, actors, collision owners, damage, projectiles, respawns, scoreboards, HUD, cameras, UI, saves and map logic. Use a bounded offline simulation for more than four identities before attempting live play. Explore an authoritative host that validates inputs and distributes snapshots. Check behavior under latency and slow clients. A lobby with eight seats does not establish an eight-player game.

## Layout editor

Open editor/index.html locally. Click or drag to place walls, spawns and pickups. Undo restores a previous layout. Save and reopen a JSON sketch. The reachability check uses a four-neighbor grid. A valid sketch has exactly the selected number of spawns, with all markers reachable. Drafts can also be saved. The schema is version 1 with 24 by 16 cells. It contains no media.

The first game integration should be a read-only inspection of an existing map, followed by reversible spawn and pickup overrides with bounds checks. Keep unknown fields unchanged. Coordinate units, geometry, vertical clearance, AI traversal, collision, scripts and the game-side importer remain open. Reject unsupported versions on load. Hash the validated document for multiplayer compatibility.

## Tests

Run Python 3.11 or newer with `python -B -m unittest discover -s tests` and Node with `node tests/layout.cjs`. Tests use synthetic data. No game or network is required.
