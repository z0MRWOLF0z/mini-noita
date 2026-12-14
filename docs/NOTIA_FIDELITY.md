# Noita fidelity: what is real, what is approximated, what is missing

Noita is proprietary. Its source and exact material constants are not public, so this
engine is a faithful re-implementation of the *published* architecture (GDC 2019
"Exploring the Tech and Design of Noita", Nolla Games' Falling Everything), not a copy.
Every tunable number lives in `MaterialProps`, `PixelBodyConfig` or `CharacterConfig`.

## Implemented and tested (CMake: `ctest`, 5 suites, 150+ checks)
- Cell grid in 64x64 chunks with dirty rects (sleeping chunks cost nothing), bottom-to-top
  update, alternating scan direction, per-cell frame stamp, 4-pass checkerboard chunk
  scheduling for multithreading, per-chunk RNG => identical results with 1 or N threads.
- Cell types: solid, powder, liquid, gas, fire. Density displacement, 45 degree piles,
  liquid levelling, containment, no tunnelling.
- Fire without a temperature grid: fire_hp, autoignition, temperature_of_fire, smoke/flames,
  burn-out conversion, oxygen starvation. Steam <-> water cycle, lava+water -> rock+steam,
  acid corrosion, cryo freezing, melting.
- Explosions with material `durability` vs power, debris as flying pixel particles
  (matter conserving), gunpowder chain reactions.
- Pixel rigid bodies (Box2D 2.4.1): bitmap stamped into the grid, marching squares -> RDP ->
  ear clipping -> convex pieces, terrain colliders built on demand around bodies,
  splitting into fragments on destruction, burning, explosion impulse, buoyancy/drag,
  stacking and rolling, sleeping.
- Kinematic character controller: pixel-precise hit box, step-up over ledges, slope following,
  levitation fuel (no jump), swimming, drowning, burning/lava/acid damage, igniting scenery.

## Approximated (tuned by hand, not extracted from the game)
- All material constants, gravity, liquid viscosity, ignition probabilities, damage rates.
- Liquids use CA levelling, not a pressure model.
- Powders do not push rigid bodies.

## Added in the playable layer (`src/play/`)
- Software renderer with cave-aware light propagation, emissive materials, dynamic lights, bloom, screen shake.
- Procedural wizard (7 hats, 4 beards, 3 robe styles, 6 colour palettes) with in-game customizer and random button.
- Wand system: mana, cast delay, recharge, spread, shuffle, modifiers, triggers (payload cast on impact). Projectiles dig, burn, freeze, explode.
- 1024x1536 generated world: 5 biomes, noise caves, connecting shafts, liquid/powder/gas pools, lanterns, fungus, crystals, scaffolding,
  physics crates, 80 enemies (blob, bat, mage, zombie) built on the character controller, so fire/liquid/acid affect them.
- Save/load (cells, player, wands, enemies; rigid bodies are not saved yet). Win32 shell (UNTESTED) and a headless screenshot driver.
- Box2D v3 adapter and the old Win32 front end were deleted.

## Not done
- True chunk streaming / infinite world: the world is one fixed 1024x1536 grid (sleeping chunks are free, so it is cheap, but it is finite).
- Wang-tile generation (the generator is noise + carved tunnels, not Noita's tile system), most biomes, bosses, NPCs.
- Perks, shops, Holy Mountain, orbs, spell pickups, status effects beyond burning/drowning, per-material sound (there is no audio at all).
- Hundreds of materials (about 40 exist), pressure-based liquids, powders pushing rigid bodies.
- No comparison against the real game. The art, numbers and level layout are original/approximate; Noita is proprietary and was not copied.


---
# Pass 2: materials, status effects and visual effects (researched against the Noita wiki / GDC talk)

## Added
- **Materials: 31 -> ~100.** Real Noita names/cell types/durability/densities where published
  (oil 1.0 < acid 2.9 < sludge = freezing liquid 3.0 < water 4.0 < blood 4.1 < slime 5.0 < lava 6.0 < void liquid 14.5;
  durability: sand 4, coal 8, dense rock 10, steel 12, dense steel 13, brickwork 14).
  New: dense/cursed/frozen/volcanic/damp/toxic/vault rock, granite + lush ground, steel family (steel, dense, rusted),
  tempered glass, wax, cheese, meat, bone, cloth, cactus, crystals, gems, glowing stone, coal/gold veins; powders (salt, brass,
  copper, rust, sulphur, fungi, moss, blue sand, purifying powder, burning powder, explosive gunpowder); liquids (slime, poison,
  brine, swamp, urine, vomit, worm blood, cement, liquid fire, molten gold/glass, juhannussima) and 11 magical liquids; gases
  (toxic gas, whiskey fumes, blood/slime/poison mist).
- **Alchemy reactions:** poison+blood->slime, slime+water->slime mist, lava+blood->volcanic rock, steel rusts in water,
  teleportatium+copper->brass+smoke, midas turns powders to gold, purifying powder cleans impure liquids, molten metals
  freeze in water, cryo freezes blood/slime. Probabilities are the wiki "reaction rate" scaled by hand.
- **Stains and statuses (player and enemies):** wet / oiled / bloody / slimy / toxic last 600 frames (10 s), poisoned ~2% max HP per
  1.5 s and cannot kill, "on fire" lasts 100 frames. Wet/bloody/slimy/toxic stop ignition (lava still ignites), oil makes you burn
  2.5x longer and slip, slime slows. Magic liquids: healthium heals, acceleratium hastes, levitatium refuels flight,
  teleportatium blinks you. HUD shows each status with seconds left; sprites are tinted and drip.
- **Visuals:** per-material procedural textures (rock strata, brick + mortar, wood grain + knots, steel plates + rivets, crystal
  facets + twinkle, gold glitter, flowing lava veins + crust, popping bubbles, ice, snow, moss, ember-flecked coal, flesh),
  parallax cave back wall, depth-darkened + rippling liquids with refraction of anything inside them, shockwave refraction on
  explosions, gamma + S-curve grade, 4x4 ordered dither, animated film grain, brighter readable ambient light (mean frame
  luminance 10 -> 28 on the same scene), ambient emitters (embers, fumes, glitter, magic sparkles, lava spit, stain drips).

## Still approximated / missing (honest list)
- Noita has ~200 materials; this has ~100. Unmodelled: polymorph/berserk/pheromone/void/midas *body* effects, cement hardening, "x + air"
  reactions (damp rock sweating water, ice slowly melting), lifetime on non-gas materials.
- Colours, textures and reaction probabilities are original approximations. Noita's art and exact constants are proprietary.
- Not done from the research list: Deck/Hand/Discard wand rules, the real 8-biome path via Wang tiles, Holy Mountains/perks/orbs,
  bosses, procedural audio, fog of war, parallax *foreground*, pressure liquids (Noita does not have them either).
- The Win32 shell has still never been compiled. No side-by-side comparison with the real game has been possible.


---
# Pass 3: roster, spells, weather

- **Materials: ~100 -> 160** (every name unique; custom sets may override). Added the wood family (tree, wall, burns-forever), golden and
  diamond temple brick, silver/copper veins, fuse, TNT block, meteorite, vine/root/grass/holy grass, sandstone, marble, obsidian, basalt;
  powders (mud, sticky snow, big unstable gunpowder, yellow fungi, plastic, sodium, silver, diamond dust, charcoal, sawdust, chalk,
  glass shards); liquids (milk, pea soup, sima, cold/fungal blood, four more molten metals, weak liquid fire, 5 more magic liquids);
  gases (radioactive, magic smoke, explosion smoke, spore, plasma). New reactions: sodium + water flares, molten metals freeze in water,
  lava melts copper/silver/brass/gold and vitrifies sand, water + soil -> mud.
- **Spells: 14 -> 36.** 17 material emitters (lava, slime, blood, poison, whiskey, sand, gunpowder, snow, cement, midas, teleportatium,
  healthium, purifying powder, void, swamp gas, steam, gold), DYNAMITE, NUKE (62 px crater; power kept under durability 14 so bedrock and
  temple brick survive), TRIPLE CAST, HEAVY SHOT. **10 wands** (scroll wheel cycles them).
- **Particles/effects:** biome weather (coal dust, snowfall, fungal spores, ash, vault wisps), splash on entering liquid, kicked-up dust
  from powders, muzzle flashes tinted per spell, nuke triple shockwave + flash.

## Honest gaps
- 160 of Noita's ~200 materials. Colours/textures/reaction rates are original approximations, not Noita's data. Not "identical".
- Still missing from the research list: Deck/Hand/Discard wand rules, real biome layout (Wang tiles), Holy Mountains/perks/orbs, bosses, audio,
  fog of war, remaining magic-liquid body effects (polymorph, berserk, invisibility, protection).
- Spells are only reachable through the 10 preset wands; there is no pickup/shop/wand-editing loop yet. That is the biggest thing standing
  between this and "addicting" and is the recommended next step.


---
# Pass 4: Minecraft-style building + Teardown-style destruction (inside this engine)

- **Structural collapse (Teardown):** after any blast, mined block or dig shot, the engine flood-fills the static solids around the damage.
  A group that is not connected to the world edge, an unbreakable material (durability >= 14) or the main terrain is floating: it is cut out
  and becomes rigid pixel bodies that fall, tumble and splash. Big masses shatter into ~20x20 chunks (the body system is happiest with small
  bodies; capped at 16 new bodies per scan and 60 in total), with a dust cloud and camera rumble. Only groups touching the damaged area
  are eligible, so the world's own floating decor is not dropped. If a group touches the scan window edge the window grows (twice) so a
  whole castle is judged as one structure. Collapsed rubble is saved as plain terrain (bodies are not persisted).
- **Survival building (Minecraft):** press B to cycle off -> survival -> creative. Survival uses a 4x4-pixel block grid with a 64 px reach:
  LMB mines a block into your inventory (bedrock/temple brick are unbreakable, liquids are not collected), RMB places from stock (you start
  with 40 blocks of each of the 15 build materials; you cannot entomb yourself), wheel selects the block, a hotbar and a snapped cursor
  (green = in reach, red = too far) show what you are doing. Creative keeps the old free-paint brush.
- Frame cost stays ~6-11 ms around nuke-size blasts on the test box.

## Not done (honest)
- No crafting, tools/durability, day-night cycle or mobs-as-blocks; hotbar is the fixed list of 15 build materials.
- Collapsing bodies do not yet crush enemies; chunks stay bodies when they land (they do not re-fuse into terrain).
- The Win32 shell remains uncompiled; there is no side-by-side check against the real games.


---
# Pass 5: part-four roster (+84 materials, 244 total) and a full creative palette

- **Materials: 160 -> 244** (84 new, all names unique, appended after the old roster so core ids are unchanged).
  - Stone / ground: limestone, slate, cobblestone, pumice, ancient stone, ember rock, clay, terracotta, ceramic, asphalt, permafrost, glacier ice.
  - Crystals: quartz, amethyst, purple + yellow gems, neon glass, amber.
  - Metals: iron, bronze, copper block, lead, tin, titanium (durability 12, does not corrode).
  - Craft / plants: bamboo, bark, thatch, leaves, honeycomb, rubber (grippy + bouncy), mycelium wall.
  - Powders: ash, cinders, ember dust, clay powder, red/black sand, pumice dust, quicklime, saltpeter, **thermite** (burns at temperature 150
    and leaves molten iron), iron filings, lead dust, **coal dust and flour** (small dust explosions), sugar, pollen, fertilizer, dried moss, glitter, stardust.
  - Liquids: honey, tar, glue, sap (all very viscous), **mercury** (density 13.5: sinks under everything), napalm (sticky, burns long), petrol (lighter and
    far more volatile than oil), crude oil, ink, wine, beer, dirty water, fungal juice, blue slime, **strong acid**, **liquid nitrogen**, molten iron/lead/bronze,
    **magma** (hotter than lava), holy water (heals), cursed water, ectoplasm, ichor, liquid light.
  - Gases: **hydrogen** (lightest gas, explodes), chlorine, carbon dioxide (heavy, smothers fire), frost vapor, dust cloud, fog, wisp, nerve gas.
- **New reactions:** quicklime + water -> chalk + steam; liquid nitrogen freezes water/blood/slime and turns lava to obsidian; CO2 and frost vapor smother fire;
  lava smelts lead/iron/bronze, calcines limestone to quicklime and fires clay into ceramic/terracotta; molten metals and magma freeze in water; strong acid
  eats corrodible things 3x faster than acid; holy + cursed water neutralise; stardust + water -> mana; burnt plants leave ash; ash + water -> mud.
- **Creative build (B twice):** the wheel now steps through the *whole* material registry (not just the 15 survival blocks); the HUD shows name, swatch and index.
  Survival mode is unchanged.
- **Saves:** the file magic is now `NOITASV2`. The game registers 8 of its own materials (biome rocks, lantern, fungus, crystal) after the core set, so their ids
  moved; v4 saves are rejected cleanly instead of loading as the wrong materials.
- Tests: 293 gameplay checks (was 258) + the 5 engine suites (all green). `make build/showcase_part4` renders `out/part4_materials.png`.

## Still honest
- New colours / densities / reaction rates are original approximations, not Noita's data. Mercury, chlorine, CO2, hydrogen and nerve gas have no body
  effects beyond the existing stain/toxic system. Nothing in the generated world spawns the new materials yet (they are reachable via creative build,
  the material emitters or custom scenes), and no spell emits them.
