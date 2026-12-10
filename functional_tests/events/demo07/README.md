# demo07 functional test event files

These `.events` files are input scripts for `wog_client -E` (synthetic SDL events).
They simulate a real play session for each playable character in `data/demo07`.

Maps: map1

## Characters / actions covered

- `bob/bob_dems` (map `map1`): (no actions)
- `zed/zed_kyle` (map `map1`): (no actions)

## What each script does

1. Submits the prefilled login (Return).
2. Waits for the map/character to load.
3. Moves in all 8 directions (arrow keys + keypad) and explores the map.
4. Selects tiles near screen center.
5. Triggers every action in the character action list (click action icon, select/redo on map).
6. Moves again to confirm responsiveness, then quits.

## Usage

```bash
./build/server/bin/wog_server -l developer -i data/demo07
./build/client/bin/wog_client -l developer -H -E -u bob -p bob -c bob_dems -i 127.0.0.1 < functional_tests/events/demo07/bob_bob_dems.events
```

Notes: coordinates assume 1024x768 headless output. Action bar icons are 64x64 at bottom-left; scripts use `wheel_down`/`wheel_up` to scroll long action bars. Movement covers the starting map; crossing to other maps depends on in-map warps.
