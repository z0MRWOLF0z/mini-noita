#include "vampphysics/game/world_gen.h"
#include "vampphysics/core.h"
#include <algorithm>
#include <cmath>

namespace vampphysics::game {

WorldGenerator::WorldGenerator(Simulation& sim) : m_sim(sim) {}

u32 WorldGenerator::next_random() {
    m_rand_state = m_rand_state * 1664525u + 1013904223u;
    return m_rand_state;
}

void WorldGenerator::generate(const WorldGenParams& params) {
    m_seed = (u32)params.seed;
    m_rand_state = m_seed;

    MaterialId air = MATERIAL_NONE;
    MaterialId rock = m_sim.materials().find_by_name("ROCK");
    MaterialId dirt = m_sim.materials().find_by_name("SAND"); // use sand as dirt
    MaterialId water = m_sim.materials().find_by_name("WATER");
    MaterialId lava = m_sim.materials().find_by_name("LAVA");

    // Fill entire world with rock
    for (i32 y = 0; y < m_sim.grid().height(); ++y) {
        for (i32 x = 0; x < m_sim.grid().width(); ++x) {
            if (y >= m_sim.grid().height() - 3) {
                m_sim.set_pixel(x, y, rock, 20.0f);
            } else {
                m_sim.set_pixel(x, y, air, 20.0f);
            }
        }
    }

    // Carve caves using simple random walk
    i32 cx = m_sim.grid().width() / 2;
    i32 cy = m_sim.grid().height() / 2;
    for (i32 i = 0; i < 5000; ++i) {
        // Random walk direction
        int dir = (i32)(next_random() % 4);
        switch (dir) {
        case 0: cx++; break;
        case 1: cx--; break;
        case 2: cy++; break;
        case 3: cy--; break;
        }
        // Clamp
        if (cx < 2) cx = 2;
        if (cx >= m_sim.grid().width() - 2) cx = m_sim.grid().width() - 3;
        if (cy < 2) cy = 2;
        if (cy >= m_sim.grid().height() - 2) cy = m_sim.grid().height() - 3;

        // Carve a 3x3 area
        for (i32 dy = -1; dy <= 1; ++dy) {
            for (i32 dx = -1; dx <= 1; ++dx) {
                i32 tx = cx + dx;
                i32 ty = cy + dy;
                if (m_sim.grid().in_bounds(tx, ty) && ty < m_sim.grid().height() - 3) {
                    m_sim.set_pixel(tx, ty, air, 20.0f);
                }
            }
        }
    }

    // Add some ore veins (metal)
    MaterialId metal = m_sim.materials().find_by_name("METAL");
    for (i32 v = 0; v < 20; ++v) {
        i32 ox = (i32)(next_random() % (m_sim.grid().width() - 4)) + 2;
        i32 oy = (i32)(next_random() % (m_sim.grid().height() - 6)) + 2;
        for (i32 dy = -2; dy <= 2; ++dy) {
            for (i32 dx = -2; dx <= 2; ++dx) {
                if (std::sqrt((f32)(dx*dx + dy*dy)) < 2.0f) {
                    i32 tx = ox + dx;
                    i32 ty = oy + dy;
                    if (m_sim.grid().in_bounds(tx, ty) && m_sim.pixel_material(tx, ty) == air) {
                        if ((next_random() % 100) < 60) {
                            m_sim.set_pixel(tx, ty, metal, 20.0f);
                        }
                    }
                }
            }
        }
    }

    // Add water pools
    for (i32 p = 0; p < 5; ++p) {
        i32 wx = (i32)(next_random() % (m_sim.grid().width() - 10)) + 5;
        i32 wy = (i32)(next_random() % (m_sim.grid().height() - 8)) + 5;
        for (i32 dy = 0; dy < 3; ++dy) {
            for (i32 dx = 0; dx < 8; ++dx) {
                i32 tx = wx + dx;
                i32 ty = wy + dy;
                if (m_sim.grid().in_bounds(tx, ty) && m_sim.pixel_material(tx, ty) == air) {
                    m_sim.set_pixel(tx, ty, water, 20.0f);
                }
            }
        }
    }

    // Add lava pools deep underground
    for (i32 p = 0; p < 3; ++p) {
        i32 lx = (i32)(next_random() % (m_sim.grid().width() - 10)) + 5;
        i32 ly = (i32)(next_random() % (m_sim.grid().height() - 10)) + m_sim.grid().height() / 2;
        for (i32 dy = 0; dy < 2; ++dy) {
            for (i32 dx = 0; dx < 6; ++dx) {
                i32 tx = lx + dx;
                i32 ty = ly + dy;
                if (m_sim.grid().in_bounds(tx, ty) && m_sim.pixel_material(tx, ty) == air) {
                    m_sim.set_pixel(tx, ty, lava, 800.0f);
                }
            }
        }
    }

    // Set spawn and goal (through non-const access)
    // WorldGenParams fields are const after construction; set via local copy
    // Note: spawn_pos and goal_pos are set by caller after generate()
}

void WorldGenerator::carve_room(i32 x, i32 y, i32 w, i32 h, MaterialId floor, MaterialId wall) {
    MaterialId air = MATERIAL_NONE;
    for (i32 dy = 0; dy < h; ++dy) {
        for (i32 dx = 0; dx < w; ++dx) {
            i32 tx = x + dx;
            i32 ty = y + dy;
            if (!m_sim.grid().in_bounds(tx, ty)) continue;
            if (dx == 0 || dx == w - 1 || dy == 0 || dy == h - 1) {
                m_sim.set_pixel(tx, ty, wall, 20.0f);
            } else {
                m_sim.set_pixel(tx, ty, floor, 20.0f);
            }
        }
    }
}

void WorldGenerator::add_hazards(i32 x, i32 y, i32 w, i32 h, MaterialId hazard, f32 density) {
    for (i32 dy = 0; dy < h; ++dy) {
        for (i32 dx = 0; dx < w; ++dx) {
            i32 tx = x + dx;
            i32 ty = y + dy;
            if (!m_sim.grid().in_bounds(tx, ty)) continue;
            if ((next_random() % 1000) < (u32)(density * 1000.0f)) {
                MaterialId cur = m_sim.pixel_material(tx, ty);
                if (cur == MATERIAL_NONE) {
                    m_sim.set_pixel(tx, ty, hazard, hazard == m_sim.materials().find_by_name("LAVA") ? 800.0f : 20.0f);
                }
            }
        }
    }
}

std::vector<Vec2f> WorldGenerator::get_spawn_points(i32 count, i32 min_dist_from_spawn) {
    std::vector<Vec2f> points;
    MaterialId air = MATERIAL_NONE;
    for (i32 i = 0; i < count * 10 && (i32)points.size() < count; ++i) {
        i32 x = (i32)(next_random() % m_sim.grid().width());
        i32 y = (i32)(next_random() % m_sim.grid().height());
        if (m_sim.grid().in_bounds(x, y) && m_sim.pixel_material(x, y) == air) {
            // Check ground below
            i32 below_y = y + 1;
            if (below_y < m_sim.grid().height()) {
                MaterialId below = m_sim.pixel_material(x, below_y);
                if (below != MATERIAL_NONE && m_sim.materials()[below].solid) {
                    points.push_back({(f32)x, (f32)y});
                }
            }
        }
    }
    return points;
}

} // namespace vampphysics::game
