#include "vampphysics/grid.h"
#include <algorithm>

namespace vampphysics {

Grid::Grid(i32 width, i32 height)
    : m_width(width), m_height(height),
      m_chunks_x((width + CHUNK_SIZE - 1) / CHUNK_SIZE),
      m_chunks_y((height + CHUNK_SIZE - 1) / CHUNK_SIZE),
      m_cells((size_t)width * (size_t)height),
      m_chunks((size_t)m_chunks_x * (size_t)m_chunks_y)
{
    // Give every pixel a stable random colour variant so textures do not shimmer.
    Rng r(12345);
    for (auto& c : m_cells) c.variant = (u8)r.below(256);
    wake_all();
}

const Cell& Grid::cell(i32 x, i32 y) const {
    static const Cell VOID_CELL{};
    if (!in_bounds(x, y)) return VOID_CELL;
    return m_cells[(size_t)y * m_width + x];
}

void Grid::fill(MaterialId mat) {
    for (auto& c : m_cells) {
        u8 v = c.variant;
        c = Cell{};
        c.variant = v;
        c.material = mat;
    }
    wake_all();
}

void Grid::set_cell(i32 x, i32 y, const Cell& c) {
    if (!in_bounds(x, y)) return;
    Cell& dst = m_cells[(size_t)y * m_width + x];
    u8 v = dst.variant;
    dst = c;
    // keep the pixel's own texture variant unless caller set a custom one
    if (c.variant == 0) dst.variant = v;
    wake(x, y);
}

void Grid::wake(i32 x, i32 y, i32 own_cx, i32 own_cy) {
    // Mark a 3x3 neighbourhood (clipped to the world) in the *next* rect of
    // whichever chunk each pixel lives in.
    for (i32 dy = -1; dy <= 1; ++dy) {
        for (i32 dx = -1; dx <= 1; ++dx) {
            i32 px = x + dx, py = y + dy;
            if (!in_bounds(px, py)) continue;
            i32 cx = px / CHUNK_SIZE, cy = py / CHUNK_SIZE;
            Chunk& ch = m_chunks[(size_t)cy * m_chunks_x + cx];
            if (own_cx >= 0 && (cx != own_cx || cy != own_cy)) {
                std::lock_guard<std::mutex> g(ch.lock);
                ch.next.include(px, py);
            } else {
                ch.next.include(px, py);
            }
        }
    }
}

void Grid::wake_all() {
    for (i32 cy = 0; cy < m_chunks_y; ++cy) {
        for (i32 cx = 0; cx < m_chunks_x; ++cx) {
            Chunk& ch = m_chunks[(size_t)cy * m_chunks_x + cx];
            ch.next.x0 = cx * CHUNK_SIZE;
            ch.next.y0 = cy * CHUNK_SIZE;
            ch.next.x1 = std::min(m_width, (cx + 1) * CHUNK_SIZE) - 1;
            ch.next.y1 = std::min(m_height, (cy + 1) * CHUNK_SIZE) - 1;
        }
    }
}

void Grid::begin_frame() {
    for (auto& ch : m_chunks) {
        ch.cur = ch.next;
        ch.next.clear();
    }
}

} // namespace vampphysics
