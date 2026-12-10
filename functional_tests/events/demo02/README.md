# demo02 functional test event files

These `.events` files are input scripts for `wog_client -E` (synthetic SDL events).
They simulate a real play session for each playable character in `data/demo02`.

Maps: forest, village

## Characters / actions covered

- `bob/bob_jahl` (map `village`): speak/speak, add_black, get, drop_item, get_apple, eat_apple, remove_life, hit, wear_equip, remove_equip, set_trap, disarm_trap
- `bob/bob_rig` (map `forest`): add_white, add_black, get, drop_item, get_apple, eat_apple
- `zed/zed_gil` (map `forest`): add_white, add_black, get, drop_item, get_apple, eat_apple
- `zed/zed_sli` (map `forest`): add_white, add_black, get, drop_item, get_apple, eat_apple

## What each script does

1. Submits the prefilled login (Return).
2. Waits for the map/character to load.
3. Moves in all 8 directions (arrow keys + keypad) and explores the map.
4. Selects tiles near screen center.
5. Triggers every action in the character action list (click action icon, select/redo on map).
6. Moves again to confirm responsiveness, then quits.

## Usage

```bash
./build/server/bin/wog_server -l developer -i data/demo02
./build/client/bin/wog_client -l developer -H -E -u bob -p bob -c bob_jahl -i 127.0.0.1 < functional_tests/events/demo02/bob_bob_jahl.events
```

Notes: coordinates assume 1024x768 headless output. Action bar icons are 64x64 at bottom-left; scripts use `wheel_down`/`wheel_up` to scroll long action bars. Movement covers the starting map; crossing to other maps depends on in-map warps.
