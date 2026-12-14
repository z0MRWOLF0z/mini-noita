#pragma once

#include "vampphysics/core.h"
#include "vampphysics/grid.h"
#include "vampphysics/material.h"
#include "vampphysics/simulation.h"
#include <vector>

namespace vampphysics {

class Renderer {
public:
    Renderer(i32 cell_size = 4);

    // RGBA8 image of the grid, (width*cell_size) x (height*cell_size).
    std::vector<u8> render(const Grid& grid, const MaterialSystem& materials, u32 frame = 0);
    // Same, plus flying particles.
    std::vector<u8> render(const Simulation& sim);

    i32 cell_size() const { return m_cell_size; }
    void set_cell_size(i32 s) { m_cell_size = s; }

    // colour of one pixel (before scaling); exposed for tools and tests
    static Color pixel_color(const Cell& c, const MaterialSystem& materials, u32 frame);
    // Same, but with the material's procedural texture evaluated at world position (wx, wy).
    static Color pixel_color_at(const Cell& c, const MaterialSystem& materials, u32 frame, i32 wx, i32 wy);

private:
    i32 m_cell_size = 4;
};

} // namespace vampphysics
