# Notia-Inspired C++ Game Engine + Possibility Loom — Design Spec

## 1. Intent & Constraints

- **Goal:** A 2D game engine in C++ that is "100% identical to Noita" in feel — every pixel simulated, falling-sand style matter simulation with reactions (water+fire=steam, etc.), temperature, pressure, electricity, plus rigid-body objects (player/enemies) moving through and interacting with the pixel world.
- **Possibility Loom:** An AI-authored mechanic layer on top of the simulation. The AI describes the *next observable change* using a small verb vocabulary (OBSERVE, REMEMBER, CHANGE, MOVE, CREATE, CONNECT, PRESENT). Mechanics become typed relationships, packaged as versioned "Idea Capsules" with inputs/state/rules/presentation/limits/tests.
- **Execution paths:** Assemble (existing components), Compose (new behavior from existing operations), Extend (missing native capability → trusted dev workflow).
- **Bridge:** A bounded event-and-action system connects material/simulation events to gameplay meaning, and gameplay events to supported material changes.
- **Constraint:** Written in C++. Greenfield project (empty workspace). No existing VampCoder source in this repo — integration hooks are file-based + API surface for the IDE to drive.
- **User policy:** Do not ask for approval; proceed directly to implementation.

## 2. Architecture

```
+-----------------------------------------------------------+
|  VAMPCODER HOST (IDE)                                     |
|  - file explorer / editor / terminal / preview            |
|  - drives engine via API + project files                  |
+-----------------------------------------------------------+
|  ENGINE API LAYER                                         |
|  - load/save project, start/stop sim, query world,        |
|    inject events, read/write capsule library              |
+-----------------------------------------------------------+
|  POSSIBILITY LOOM                                         |
|  - Verb compiler (OBSERVE/REMEMBER/CHANGE/MOVE/CREATE/   |
|    CONNECT/PRESENT)                                       |
|  - Idea Capsule registry (versioned, inspectable, tested) |
|  - Event → action dispatcher                              |
|  - Compose/Assemble/Extend planner                        |
+-----------------------------------------------------------+
|  GAMEPLAY / MEANING LAYER                                 |
|  - ownership, memory, goals, inventory, quests,           |
|    persistent rules                                       |
+-----------------------------------------------------------+
|  EVENT-AND-ACTION BRIDGE                                  |
|  - material event ↔ gameplay meaning                      |
|  - gameplay event ↔ supported material change             |
+-----------------------------------------------------------+
|  SIMULATION LAYER                                         |
|  - Pixel grid (cellular automaton, Noita-style)           |
|  - Material system + reactions                            |
|  - Pixel physics: gravity, pressure, temp, fluid, electricity |
|  - Rigid bodies (player, enemies) ↔ pixel collisions      |
+-----------------------------------------------------------+
|  RENDERING                                                |
|  - Pixel grid → screen (shaders / software)               |
+-----------------------------------------------------------+
|  PLATFORM (SDL2 window + input if available, else bare)   |
+-----------------------------------------------------------+
```

## 3. Core Components

### 3.1 Pixel Grid & Simulation Loop
- Fixed-resolution 2D grid of cells. Each cell holds: material ID, temperature, pressure/charge, and a few state bytes.
- Double-buffered updates each tick: read from current, write to next, swap.
- Sub-step loop: multiple physics sub-steps per render frame for stability.
- Order: gravity/drift → reactions → heat diffusion → pressure/fluid → rigid-body coupling.

### 3.2 Material System
- Materials: AIR, SAND, WATER, FIRE, ACID, OIL, WOOD, ROCK, STEAM, SMOKE, LAVA, ICE, METAL, POWDER, etc.
- Each material has properties: density, viscosity, flammability, conductivity, burn temperature, reaction table.
- Reactions defined as pairs: material A + material B → result(s) + heat/spark/pressure.
- Example: WATER + FIRE → STEAM + heat; OIL + FIRE → sustained FIRE; WATER + LAVA → ROCK + STEAM.

### 3.3 Pixel Physics
- **Gravity:** particles fall if cell below is lighter/movable.
- **Drift:** sand settles at angle of repose; water flows sideways.
- **Fluid:** pressure-based water flow, incompressibility approximations.
- **Heat:** temperature diffuses between neighbors; fire spreads to flammable; ice melts above 0°C; water boils at 100°C.
- **Pressure:** compressible gases (steam/smoke) expand into lower-pressure cells.
- **Electricity:** conductive materials carry charge along paths.

### 3.4 Rigid Body Layer
- Axis-aligned bounding boxes / circles for player, enemies, projectiles.
- Collision against pixel grid: reads cell materials under the body, applies displacement + damage.
- Bodies can "push" pixels (digging, splashing water).

### 3.5 Rendering
- Each cell drawn as a colored quad/triangle with material color modified by temperature (heat glow) and state.
- Optional SDL2 window; software fallback renders to a bitmap buffer.

### 3.6 Possibility Loom (AI-authored mechanics)
- **Verbs:** OBSERVE (query world state), REMEMBER (persist state), CHANGE (alter material/property), MOVE (apply force/motion), CREATE (spawn entity/effect), CONNECT (wire event→action), PRESENT (visual/audio feedback).
- **Capsule:** {meaning, inputs, state, rules, presentation, limits, tests}. Versioned. Inspectable.
- **Execution paths:** Assemble / Compose / Extend.
- **Bridge:** Simulation emits material events (cell changed, fire started, body entered); Loom subscribes and fires capsule rules. Gameplay can request material changes back into the sim.

### 3.7 VampCoder Integration
- Project format: JSON describing world size, initial materials, capsule library, entity definitions.
- API: `engine_load_project`, `engine_step`, `engine_get_pixel`, `engine_set_pixel`, `engine_inject_event`, `engine_list_capsules`, `engine_preview_frame`.
- Headless mode for testing/capsule validation; preview mode for the IDE viewport.

## 4. Data Flow (example: "freeze water → machine remembers → door opens")

1. Player casts freeze on water cell → sim changes WATER→ICE, emits `cell_material_changed` event.
2. Loom subscribes to `cell_material_changed` with rule: IF new==ICE AND nearby machine → increment machine.freeze_count.
3. When freeze_count==3 → rule fires: CREATE door_open event + CHANGE cave lighting.
4. Bridge: door_open → rigid-body door moves; lighting change → sim updates ambient light pixels.

## 5. Testing Strategy
- Capsule tests run in disposable simulations (headless).
- Each capsule declares observable conditions; engine simulates N ticks and checks conditions.
- Rejection if unsafe/impossible/over-budget.

## 6. Build
- CMake, MSVC (cl.exe) on Windows. No external runtime dependencies beyond the C++ standard library; SDL2 optional for windowing.