# demo09 functional test event files

These `.events` files are input scripts for `wog_client -E` (synthetic SDL events).
They simulate a real play session for each playable character in `data/demo09`.

Maps: C0, C10female, C10male, C11female, C11male, C12female, C12male, C13female, C13male, C14female, C14male, C15female, C15male, C16female, C16male, C17female, C17male, C18female, C18male, C19female, C19male, C1female, C1femaleelf, C1femalehuman, C1femaleorc, C1male, C1maleelf, C1malehuman, C1maleorc, C20female, C20male, C21female, C21male, C22female, C22male, C23female, C23male, C24female, C24male, C25female, C25male, C26female, C26male, C27female, C27male, C28female, C28male, C2female, C2femaleelf, C2femalehuman, C2femaleorc, C2male, C2maleelf, C2malehuman, C2maleorc, C3female, C3femaleelf, C3femalehuman, C3femaleorc, C3male, C3maleelf, C3malehuman, C3maleorc, C4female, C4femaleelf, C4femalehuman, C4femaleorc, C4male, C4maleelf, C4malehuman, C4maleorc, C5female, C5femaleelf, C5femalehuman, C5femaleorc, C5male, C5maleelf, C5malehuman, C5maleorc, C6female, C6femaleelf, C6femalehuman, C6femaleorc, C6male, C6maleelf, C6malehuman, C6maleorc, C7female, C7male, C7maleelf, C7malehuman, C7maleorc, C8female, C8male, C9female, C9male, Crowns.lic, M-1_-1, M-1_0, M-1_1, M0_-1, M0_0, M0_1, M0_2, M1_0, M1_1, arabic_room1, arabic_room2, dungeon, guardroom, inn, littleroom, mine01, mine02, mine03, mine04, prison, stall, throne, throne_east, throne_west, tower_east, tower_west

## Characters / actions covered

- `bob/bob_wanda` (map `M0_0`): summon_cat_white, summon_cat_black, summon_cat_white1, summon_cat_golden, summon_cat_brown, summon_cat_black1, summon_rat, summon_bat, summon_bat_red, summon_dog, summon_dog_white, summon_dog_brown, summon_dog_golden, summon_dog_black, summon_chicken, summon_turkey, summon_goat, summon_pig, summon_cow, summon_horse_brown, summon_horse_black, summon_horse_gray, summon_horse_golden, summon_horse_white, summon_lama, summon_elephant, summon_sheep, summon_fish1, summon_fish2, summon_fish3, summon_fish4, summon_fish5, summon_flappy
- `bob/bob_sara` (map `M0_0`): set_coin_gold, set_coin_silver, set_coin_copper, set_crystal_red, set_fountain, set_campfire, set_campfire2, set_boil, set_fireplace, set_treesnow, set_tree, set_treeorange1, set_treeorange2, set_treeautumn1, set_treeautumn2, set_treeautumn3, set_treeautumn4, set_treeautumn5, set_treeautumn6, set_treeblue1, set_treeblue2, set_treebrown1, set_treebrown2, set_treebrown3, set_treebrown4, set_treecherry1, set_treecherry2, set_treegreen1, set_treegreen2, set_treeyellow1, set_treeyellow2, set_treeyellow3, set_treeyellow4
- `bob/bob_oli` (map `C0`): (no actions)
- `bob/bob_maskman` (map `M0_0`): summon_dragon, summon_red_dragon, summon_casamonstro, summon_grue, summon_ghost, summon_small_demon, summon_bee, summon_beetle, summon_imp_blue, summon_imp_blue_sword, summon_imp_blue_sword_shield, summon_imp_blue_pitchfork, summon_imp_blue_pitchfork_shield, summon_imp_green, summon_imp_green_sword, summon_imp_green_sword_shield, summon_imp_green_pitchfork, summon_imp_green_pitchfork_shield, summon_imp_red, summon_imp_red_sword, summon_imp_red_sword_shield, summon_imp_red_pitchfork, summon_imp_red_pitchfork_shield, summon_spider01, summon_spider02, summon_spider03, summon_spider04, summon_spider05, summon_spider06, summon_spider07, summon_spider08, summon_spider09, summon_spider10, summon_spider11
- `bob/bob_kurtz` (map `M0_0`): set_ship, summon_royal_guard, set_castle, set_castle1, set_castle2, set_castle3, set_castle4, set_castle7, set_castle8, set_castle9, set_castle10, set_castle11, set_castle12, set_castle13, set_castle14

## What each script does

1. Submits the prefilled login (Return).
2. Waits for the map/character to load.
3. Moves in all 8 directions (arrow keys + keypad) and explores the map.
4. Selects tiles near screen center.
5. Triggers every action in the character action list (click action icon, select/redo on map).
6. Moves again to confirm responsiveness, then quits.

## Usage

```bash
./build/server/bin/wog_server -l developer -i data/demo09
./build/client/bin/wog_client -l developer -H -E -u bob -p bob -c bob_wanda -i 127.0.0.1 < functional_tests/events/demo09/bob_bob_wanda.events
```

Notes: coordinates assume 1024x768 headless output. Action bar icons are 64x64 at bottom-left; scripts use `wheel_down`/`wheel_up` to scroll long action bars. Movement covers the starting map; crossing to other maps depends on in-map warps.
