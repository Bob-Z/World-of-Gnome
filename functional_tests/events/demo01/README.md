# Demo01 functional test event files

These `.events` files are input scripts for `wog_client -E` (synthetic SDL
events read from stdin). They simulate a real play session for each playable
character in `data/demo01`.

## Coverage

Demo01 has 1 map (`map1`, 32x32) and 5 playable characters across 2 users:

- `bob/bob_terrus` (god): moves in all 8 directions, selects tiles, uses
  `add_ground`, `add_sea`, `add_dolphin`, `add_flower`
- `bob/bob_fyr` (lich): moves in all 8 directions, selects tiles, uses
  `add_black_dragon`, `add_dungeon`, `add_dungeon_floor`, `add_dungeon_wall`,
  `add_skeleton`
- `bob/bob_flop` (human): moves in all 8 directions, selects target, uses `hit`
- `zed/zed_chiriu` (god): moves in all 8 directions, selects tiles, uses
  `add_ground`, `add_sea`, `add_dolphin`, `add_flower`
- `zed/zed_morg` (lich): moves in all 8 directions, selects tiles, uses
  `add_black_dragon`, `add_dungeon`, `add_dungeon_floor`, `add_dungeon_wall`,
  `add_skeleton`

Each script:
1. Submits the prefilled login (Return).
2. Waits for the map/character to load.
3. Moves using arrow keys and keypad (all 8 directions).
4. Clicks map tiles near screen center to select tiles.
5. Triggers every action listed in the character's `action` list by clicking
   its action-bar icon, then selecting/redoing on map tiles.
6. Moves again to confirm responsiveness, then quits.

## Usage

Start the server with demo01 data, then run a client with one of these files:

```bash
# Server (terminal 1)
./build/server/bin/wog_server -l developer -i data/demo01

# Client (terminal 2) - headless
./build/client/bin/wog_client -l developer -H -E -u bob -p bob -c bob_terrus -i 127.0.0.1 \
  < functional_tests/events/demo01/bob_bob_terrus.events
```

To run against a real display (for visual verification), drop `-H`:

```bash
./build/client/bin/wog_client -l developer -E -u bob -p bob -c bob_terrus -i 127.0.0.1 \
  < functional_tests/events/demo01/bob_bob_terrus.events
```

## Notes

- Coordinates assume the default headless output size (1024x768). Action bar
  icons are 64x64 at the bottom-left of the screen; map clicks target the
  center area where the camera follows the player.
- The scripts are deterministic but timing-dependent (they use `wait`).
  Increase waits if running on a slow machine.
- `hit` requires a selected character target; in a solo run it exercises the
  action path (the server reports no target) which is still a valid action.
