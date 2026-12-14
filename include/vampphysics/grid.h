#pragma once

#include "vampphysics/core.h"
#include <mutex>
#include <vector>

namespace vampphysics {

// ---------------------------------------------------------------------------
// Cell flags
// ---------------------------------------------------------------------------
// NOTE: The legacy FLAG_MOVABLE/FLUID/... bits were material *properties* that
// were copied into every cell. They now live on the material (MaterialProps)
// and are looked up on demand. Only genuine per-cell *state* remains here.
enum CellFlags : u8 {
    FLAG_NONE    = 0,
    FLAG_ON_FIRE = 1 << 0,   // this pixel is burning (burnable materials, lava)
    FLAG_BODY    = 1 << 1,   // pixel belongs to a rigid body (see `body`)
    FLAG_STAINED = 1 << 2,   // reserved for liquid stains
    FLAG_FROZEN  = 1 << 3,   // reserved
};

// One simulated pixel. 12 bytes. No per-cell temperature: Noita does not have
// a temperature field either; heat is expressed through fire / ignition.
struct Cell {
    MaterialId material = MATERIAL_NONE;
    u16 hp      = 0;   // burn time left (ON_FIRE / fire), gas lifetime left
    u16 body    = 0;   // rigid-body id (+1) when FLAG_BODY is set
    u8  flags   = FLAG_NONE;
    u8  stamp   = 0;   // frame stamp of the last update (prevents double moves)
    u8  variant = 0;   // per-pixel random, used for colour texture
    i8  vx      = 0;   // horizontal momentum (1/8 px per frame)
    i8  vy      = 0;   // vertical momentum / fall speed (1/8 px per frame)
};

// Axis-aligned dirty rectangle in world coordinates (inclusive). Noita keeps
// one per 64x64 chunk so that sleeping areas cost nothing.
struct DirtyRect {
    i32 x0 = 1, y0 = 1, x1 = 0, y1 = 0;   // empty when x0 > x1
    bool empty() const { return x0 > x1 || y0 > y1; }
    void clear() { x0 = 1; y0 = 1; x1 = 0; y1 = 0; }
    void include(i32 x, i32 y) {
        if (empty()) { x0 = x1 = x; y0 = y1 = y; return; }
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
};

struct Chunk {
    DirtyRect cur;    // region to update this frame
    DirtyRect next;   // region accumulated for next frame
    std::mutex lock;  // only taken for cross-chunk wake-ups
    Chunk() = default;
    Chunk(const Chunk&) : cur(), next() {}
    Chunk& operator=(const Chunk&) { return *this; }
};

class Grid {
public:
    Grid() = default;
    Grid(i32 width, i32 height);

    i32 width() const { return m_width; }
    i32 height() const { return m_height; }
    i32 cell_count() const { return m_width * m_height; }
    i32 chunks_x() const { return m_chunks_x; }
    i32 chunks_y() const { return m_chunks_y; }

    bool in_bounds(i32 x, i32 y) const { return x >= 0 && x < m_width && y >= 0 && y < m_height; }
    bool in_bounds(const Vec2i& p) const { return in_bounds(p.x, p.y); }
    i32 index(i32 x, i32 y) const { return y * m_width + x; }

    // Read access. Out of bounds returns a VOID cell (material 0, never written).
    const Cell& cell(i32 x, i32 y) const;
    const Cell& cell(const Vec2i& p) const { return cell(p.x, p.y); }

    // Unchecked, for the simulation core.
    Cell& at(i32 x, i32 y) { return m_cells[(size_t)y * m_width + x]; }
    const Cell& at(i32 x, i32 y) const { return m_cells[(size_t)y * m_width + x]; }

    // Write a cell and wake the surrounding area.
    void set_cell(i32 x, i32 y, const Cell& c);
    void set_cell(const Vec2i& p, const Cell& c) { set_cell(p.x, p.y, c); }

    void fill(MaterialId mat);

    // --- dirty rect / chunk handling ---------------------------------------
    Chunk& chunk_at(i32 cx, i32 cy) { return m_chunks[(size_t)cy * m_chunks_x + cx]; }
    // Mark a pixel (and its 8 neighbours) as needing an update next frame.
    // `lock_foreign` must be true when called from a worker thread.
    void wake(i32 x, i32 y, i32 own_chunk_x = -1, i32 own_chunk_y = -1);
    void wake_all();
    // Rotate dirty rects at the start of a frame (next -> cur).
    void begin_frame();

    const std::vector<Cell>& current_buffer() const { return m_cells; }
    std::vector<Cell>& current_buffer() { return m_cells; }

private:
    i32 m_width = 0, m_height = 0;
    i32 m_chunks_x = 0, m_chunks_y = 0;
    std::vector<Cell> m_cells;
    std::vector<Chunk> m_chunks;
};

} // namespace vampphysics
