# Notia - playable build

Build (Windows, MSVC):  `cmake -B build && cmake --build build --config Release` -> `build/Release/notia.exe`
Build (any g++, no CMake):  `make build/notia_headless build/test_play`
**The Win32 window (`src/play/main_win32.cpp`) was written without a Windows toolchain and has never been compiled.**
Everything else was built and tested with g++ 13 (118 gameplay checks in `test_play`, plus the 5 original engine suites).

## Controls
| Key | Action |
|---|---|
| A / D | walk |
| W / Space | levitate (fuel bar "FLY", recharges on the ground) |
| Mouse / LMB | aim / cast current wand |
| 1-4 or wheel | choose wand |
| Tab | **character customizer** (Up/Down field, Left/Right change, G random) |
| B | build mode (press: survival -> creative -> off). Creative: LMB paint, RMB erase, **wheel = any of the 244 materials** |
| R | respawn after death |
| F5 / F9 | save / load (`noita_save.dat`) |
| F3 | debug overlay |

## Wands (all four are editable data in `Game::make_wands`)
* SPARK WAND: spark, double cast, spark, spark
* BOMB CASTER: **trigger** -> firebolt carrying a bomb payload (explodes where the firebolt lands)
* MINER: digging bolt, speed up, digging bolt, lightning
* ALCHEMIST (shuffle): water, oil, acid, frost, firebolt

Spells: spark, firebolt, digging bolt, bomb (2 s fuse), water/oil/acid flasks, frost bolt (freezes water, cools lava), lightning (instant arc).
Modifiers: double cast, speed up, damage plus, trigger. Wands have mana, mana charge, cast delay, recharge, spread, shuffle.

## Visual pipeline (all software, 480x270 internal, 1 cell = 1 pixel)
cell shading (lit top edges, shimmering liquid surfaces, per-biome backgrounds) -> emissive materials (lava, fire, burning pixels,
slime, fungus, crystals, lanterns) feed a **light-propagation grid** that flows around cave walls -> dynamic lights (player, wand tip,
projectiles, explosions, burning enemies) -> additive effects (sparks, embers, shockwave rings, glowing projectiles) -> **bloom** ->
vignette / hit flash / death desaturation, screen shake.
