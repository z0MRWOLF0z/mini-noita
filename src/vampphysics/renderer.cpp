#include "vampphysics/renderer.h"
#include <algorithm>
#include <cmath>

namespace vampphysics {

Renderer::Renderer(i32 cell_size) : m_cell_size(std::max(1, cell_size)) {}

static inline u8 clamp8(i32 v) { return (u8)std::clamp(v, 0, 255); }

static inline u32 hash2(i32 x, i32 y) {
    u32 h = (u32)x * 374761393u + (u32)y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16);
}
static inline f32 hf(i32 x, i32 y) { return (hash2(x, y) & 1023u) * (1.0f / 1023.0f); }
// smooth value noise
static f32 vnoise(f32 x, f32 y) {
    i32 xi = (i32)std::floor(x), yi = (i32)std::floor(y); f32 tx = x - xi, ty = y - yi;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    f32 a = hf(xi, yi), b = hf(xi + 1, yi), c = hf(xi, yi + 1), d = hf(xi + 1, yi + 1);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}

struct TexMod { i32 d = 0; i32 r = 0, g = 0, b = 0; };   // brightness delta + additive tint

// Procedural stand-ins for Noita's data/materials_gfx textures.
static TexMod texture_mod(u8 tex, i32 wx, i32 wy, u32 frame, u8 variant) {
    TexMod m;
    switch (tex) {
    case TEX_ROCK: {
        f32 strata = std::sin((wy + (wx >> 3) * 2) * 0.55f) * 6.0f;
        f32 n = hf(wx, wy);
        m.d = (i32)strata + (n < 0.07f ? -22 : n > 0.94f ? 18 : 0);
        if (hash2(wx / 5, wy / 3) % 29 == 0) m.d -= 10;             // cracks / pits
    } break;
    case TEX_BRICK: {
        const i32 bh = 6, bw = 12; i32 row = wy / bh; i32 off = (row & 1) ? bw / 2 : 0; i32 bx = (wx + off) % bw; if (bx < 0) bx += bw;
        i32 by = wy % bh; if (by < 0) by += bh;
        if (by == 0 || bx == 0) m.d = -34;                                          // mortar
        else m.d = (i32)(hf((wx + off) / bw, row) * 26.0f) - 13 + (by == 1 ? 8 : 0) + (hf(wx, wy) < 0.08f ? -8 : 0);
    } break;
    case TEX_WOOD: {
        f32 g = std::sin(wx * 1.7f + vnoise(wx * 0.3f, wy * 0.08f) * 6.0f) * 9.0f;
        m.d = (i32)g + (hf(wx, wy) < 0.05f ? -14 : 0);
        if (hash2(wx / 9, wy / 11) % 23 == 0 && ((wx % 9) < 3)) m.d -= 18;     // knots
    } break;
    case TEX_METAL: {
        i32 px = wx % 10, py = wy % 8; if (px < 0) px += 10; if (py < 0) py += 8;
        if (py == 0) m.d = 16; else if (py == 7) m.d = -20; else if (px == 0) m.d = -14;
        else m.d = (i32)((hf(wx, wy) - 0.5f) * 10.0f);
        if (px == 2 && (py == 2 || py == 5)) m.d += 26;                          // rivets
    } break;
    case TEX_CRYSTAL: {
        i32 f = ((wx + wy) / 4 + (wx - wy) / 5) & 3;
        m.d = (f == 0 ? 22 : f == 1 ? 6 : f == 2 ? -10 : -20);
        u32 tw = (hash2(wx, wy) + frame / 6u) % 211u;
        if (tw == 0) { m.d += 60; m.r += 40; m.g += 40; m.b += 60; }                // twinkle
    } break;
    case TEX_SPARKLE: {
        m.d = (i32)((hf(wx, wy) - 0.5f) * 20.0f);
        u32 tw = (hash2(wx, wy) + frame / 5u) % 97u;
        if (tw == 0) { m.d += 90; m.r += 40; m.g += 40; m.b += 30; }                // glitter
    } break;
    case TEX_GRAIN: {
        m.d = (i32)((hf(wx, wy) - 0.5f) * 22.0f) + (i32)(std::sin(wy * 0.8f + wx * 0.05f) * 4.0f);
    } break;
    case TEX_LAVA: {
        f32 t = frame * 0.02f;
        f32 n = vnoise(wx * 0.16f + t, wy * 0.16f - t * 0.6f) + 0.5f * vnoise(wx * 0.35f - t, wy * 0.35f);
        if (n > 1.0f) { m.d = 40; m.g += 50; m.b += 10; }                           // bright flowing veins
        else if (n < 0.55f) { m.d = -48; m.g -= 18; }                               // cooling crust
        else m.d = (i32)((n - 0.8f) * 60.0f);
    } break;
    case TEX_BUBBLE: {
        f32 t = frame * 0.03f;
        f32 n = vnoise(wx * 0.22f + t, wy * 0.22f + t * 0.5f);
        m.d = (i32)((n - 0.5f) * 30.0f);
        u32 b = (hash2(wx / 2, wy / 2) + frame / 9u) % 83u;
        if (b == 0) { m.d += 48; m.r += 20; m.g += 30; m.b += 20; }                 // popping bubble
    } break;
    case TEX_ICE: {
        i32 f = (wx * 3 - wy * 2) / 5; m.d = ((f & 3) == 0 ? 18 : (f & 3) == 2 ? -8 : 0);
        if (hf(wx, wy) > 0.96f) { m.d += 34; m.b += 20; }
    } break;
    case TEX_SNOW: m.d = (i32)((hf(wx, wy) - 0.35f) * 18.0f); break;
    case TEX_MOSS: {
        f32 n = vnoise(wx * 0.4f, wy * 0.4f); m.d = (i32)((n - 0.5f) * 36.0f); m.g += (i32)(n * 16.0f);
    } break;
    case TEX_EMBER: {
        m.d = (i32)((hf(wx, wy) - 0.5f) * 14.0f);
        u32 e = (hash2(wx, wy) + frame / 12u) % 61u;
        if (e == 0) { m.d += 20; m.r += 110; m.g += 40; }                           // glowing ember in the coal
    } break;
    case TEX_FLESH: {
        f32 n = vnoise(wx * 0.3f, wy * 0.3f); m.d = (i32)((n - 0.5f) * 34.0f); m.r += (i32)(n * 12.0f);
    } break;
    case TEX_WATER: {
        m.d = (i32)(std::sin(wx * 0.45f + frame * 0.07f + wy * 0.2f) * 5.0f + (hf(wx, wy) - 0.5f) * 6.0f);
    } break;
    default: break;
    }
    (void)variant;
    return m;
}

Color Renderer::pixel_color(const Cell& c, const MaterialSystem& materials, u32 frame) {
    return pixel_color_at(c, materials, frame, (i32)((c.variant * 7u) & 255u), (i32)((c.variant * 13u) & 255u));
}

Color Renderer::pixel_color_at(const Cell& c, const MaterialSystem& materials, u32 frame, i32 wx, i32 wy) {
    const Color bg{24, 26, 34, 255};
    if (c.material == MATERIAL_NONE) return bg;
    const MaterialProps& p = materials[c.material];
    i32 shade = ((i32)c.variant - 128) * (i32)p.color_variation / 128;
    i32 r = p.color.r + shade, g = p.color.g + shade, b = p.color.b + shade;

    if (p.texture != TEX_NONE) {
        TexMod t = texture_mod(p.texture, wx, wy, frame, c.variant);
        r += t.d + t.r; g += t.d + t.g; b += t.d + t.b;
    }

    if (p.type == CellType::Fire) {
        // flames flicker between deep red, orange and yellow-white at the tips
        i32 t = (i32)((c.variant + frame * 37u + c.hp * 11u) & 63u);
        r = 255; g = 70 + t * 2; b = 10 + (t > 48 ? (t - 48) * 12 : 0);
        if (c.hp < 8) { r = 200 + c.hp * 6; g = 40 + c.hp * 10; b = 10; }          // dying flames go red
    } else if (p.glow > 0.0f) {
        i32 t = (i32)((c.variant * 3u + frame * 5u) & 31u);
        i32 boost = (i32)(p.glow * (t - 8));
        r += boost; g += boost / 2;
    }
    if (c.flags & FLAG_ON_FIRE) {
        // burning pixels glow orange
        i32 t = (i32)((c.variant + frame * 29u) & 31u);
        r = (r * 2 + 255) / 3; g = (g * 3 + (110 + t * 3)) / 4; b = (b * 3 + 20) / 4;
    }
    // translucent materials are blended over the cave background
    i32 a = p.color.a;
    if (a < 255) {
        r = (r * a + bg.r * (255 - a)) / 255;
        g = (g * a + bg.g * (255 - a)) / 255;
        b = (b * a + bg.b * (255 - a)) / 255;
    }
    return Color{clamp8(r), clamp8(g), clamp8(b), 255};
}

std::vector<u8> Renderer::render(const Grid& grid, const MaterialSystem& materials, u32 frame) {
    i32 w = grid.width() * m_cell_size;
    i32 h = grid.height() * m_cell_size;
    std::vector<u8> buf((size_t)w * (size_t)h * 4, 0);
    for (i32 y = 0; y < grid.height(); ++y) {
        for (i32 x = 0; x < grid.width(); ++x) {
            Color col = pixel_color(grid.cell(x, y), materials, frame);
            i32 bx = x * m_cell_size, by = y * m_cell_size;
            for (i32 dy = 0; dy < m_cell_size; ++dy) {
                for (i32 dx = 0; dx < m_cell_size; ++dx) {
                    size_t i = ((size_t)(by + dy) * (size_t)w + (size_t)(bx + dx)) * 4;
                    buf[i] = col.r; buf[i + 1] = col.g; buf[i + 2] = col.b; buf[i + 3] = 255;
                }
            }
        }
    }
    return buf;
}

std::vector<u8> Renderer::render(const Simulation& sim) {
    std::vector<u8> buf = render(sim.grid(), sim.materials(), (u32)sim.tick());
    const i32 w = sim.grid().width() * m_cell_size;
    for (const Particle& p : sim.particles()) {
        i32 x = (i32)std::floor(p.pos.x), y = (i32)std::floor(p.pos.y);
        if (!sim.grid().in_bounds(x, y)) continue;
        Cell tmp; tmp.material = p.material; tmp.variant = p.variant;
        if (p.on_fire) tmp.flags |= FLAG_ON_FIRE;
        Color col = pixel_color(tmp, sim.materials(), (u32)sim.tick());
        for (i32 dy = 0; dy < m_cell_size; ++dy)
            for (i32 dx = 0; dx < m_cell_size; ++dx) {
                size_t i = ((size_t)(y * m_cell_size + dy) * (size_t)w + (size_t)(x * m_cell_size + dx)) * 4;
                buf[i] = col.r; buf[i + 1] = col.g; buf[i + 2] = col.b; buf[i + 3] = 255;
            }
    }
    return buf;
}

} // namespace vampphysics
