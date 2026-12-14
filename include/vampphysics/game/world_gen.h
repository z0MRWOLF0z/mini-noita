#pragma once

#include "vampphysics/core.h"
#include "vampphysics/simulation.h"
#include <vector>
#include <string>
#include <cstdint>

namespace vampphysics::game {

struct WorldArea {
    std::string name;
    i32 x, y, w, h;
    MaterialId fill_material = MATERIAL_NONE;
    MaterialId hazard_material = MATERIAL_NONE;
    f32 hazard_density = 0.0f; // 0..1 chance of hazard cell
};

struct WorldGenParams {
    i32 width = 128;
    i32 height = 128;
    i32 seed = 0;
    Vec2f spawn_pos{0, 0};
    Vec2f goal_pos{0, 0};
};

class WorldGenerator {
public:
    WorldGenerator(Simulation& sim);

    // Generate a complete world
    void generate(const WorldGenParams& params);

    // Place a room/area
    void carve_room(i32 x, i32 y, i32 w, i32 h, MaterialId floor, MaterialId wall);

    // Add hazards (lava pools, acid pits)
    void add_hazards(i32 x, i32 y, i32 w, i32 h, MaterialId hazard, f32 density);

    // Place items/enemies in world (called by game)
    std::vector<Vec2f> get_spawn_points(i32 count, i32 min_dist_from_spawn);

private:
    Simulation& m_sim;
    i32 m_seed = 0;

    // Simple deterministic random
    u32 m_rand_state = 1;
    u32 next_random();

    void generate_terrain(i32 width, i32 height);
    void place_ores_and_caves(i32 width, i32 height);
};

} // namespace vampphysics::game
