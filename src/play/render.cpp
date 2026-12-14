#include "vampphysics/play/play.h"
#include "vampphysics/renderer.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace vampphysics::play {


static constexpr int LS = 4;                            // light-map cell size in pixels
static constexpr int LW = (VIEW_W + LS - 1) / LS, LH = (VIEW_H + LS - 1) / LS;
static constexpr int BS = 4;                            // bloom buffer scale
static constexpr int BW = VIEW_W / BS, BH = (VIEW_H + BS - 1) / BS;

struct Game::RenderState {
    std::vector<float> acc = std::vector<float>(LW * LH * 3), A = std::vector<float>(LW * LH * 3), B = std::vector<float>(LW * LH * 3);
    std::vector<u8> opaque = std::vector<u8>(LW * LH);
    bool lit_valid = false;
    std::vector<u8> emit = std::vector<u8>(VIEW_W * VIEW_H);
    std::vector<float> bl = std::vector<float>(BW * BH * 3), bl2 = std::vector<float>(BW * BH * 3);
    std::vector<u8> liq = std::vector<u8>(VIEW_W * VIEW_H);     // 1 where the pixel shows a liquid (for ripple/refraction)
    std::vector<u8> snap;                                       // frame copy used by the distortion passes
};

static inline u32 hash2(int x, int y) {
    u32 h = (u32)x * 374761393u + (u32)y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16);
}
static inline u8 c8(float v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }

// ---------------------------------------------------------------- background ----
static inline float hf01(int x, int y) { return (hash2(x, y) & 1023u) * (1.0f / 1023.0f); }
static float vnoise01(float x, float y) {
    int xi = (int)std::floor(x), yi = (int)std::floor(y); float tx = x - xi, ty = y - yi;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    float a = hf01(xi, yi), b = hf01(xi + 1, yi), c = hf01(xi, yi + 1), d = hf01(xi + 1, yi + 1);
    float top = a + (b - a) * tx, bot = c + (d - c) * tx; return top + (bot - top) * ty;
}
// Cave back wall. (px, py) are PARALLAX coordinates: the wall scrolls slower than the world,
// which is what gives Noita's caves their depth.
static Color background(int px, int py, int biome) {
    static const Color T[5] = {{108, 84, 74}, {78, 98, 130}, {64, 112, 92}, {128, 74, 66}, {98, 80, 136}};
    Color t = T[biome];
    float big = vnoise01(px * 0.035f, py * 0.035f), mid = vnoise01(px * 0.11f + 40.f, py * 0.11f);
    float v = 0.62f + 0.46f * big + 0.20f * (mid - 0.5f);
    // layered rock strata and slab seams
    int row = py / 14; int off = (row & 1) ? 11 : 0;
    float seam = ((py % 14) == 0 || ((px + off) % 22) == 0) ? 0.80f : 1.0f;
    float pit = hf01(px >> 1, py >> 1) < 0.05f ? 0.82f : 1.0f;
    float n = 0.93f + 0.07f * hf01(px, py);
    v *= seam * pit * n;
    return Color{c8(t.r * v), c8(t.g * v), c8(t.b * v)};
}

// Tints the pixels a draw call changed (wizards are drawn straight onto the canvas) so that
// stains show: wet = blue sheen, oiled = dark gloss, bloody = red, slimy/toxic = green.
struct StainView { float wet = 0, oiled = 0, bloody = 0, slimy = 0, toxic = 0, poisoned = 0; };
static Vec2f draw_wizard_stained(Canvas& cv, int fx, int fy, const PlayerLook& look, const Pose& pose, const StainView& st, u32 frame) {
    const int X0 = fx - 14, Y0 = fy - 34, W = 29, H = 38;
    const bool any = st.wet > 0 || st.oiled > 0 || st.bloody > 0 || st.slimy > 0 || st.toxic > 0 || st.poisoned > 0;
    std::vector<u8> before;
    if (any) { before.resize((size_t)W * H * 4); for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { Color c = cv.get(X0 + x, Y0 + y); u8* q = &before[((size_t)y * W + x) * 4]; q[0] = c.r; q[1] = c.g; q[2] = c.b; } }
    Vec2f tip = draw_wizard(cv, fx, fy, look, pose);
    if (!any) return tip;
    auto fade = [](float t) { return t > 1.0f ? 1.0f : t * 0.9f + 0.1f; };
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        Color now = cv.get(X0 + x, Y0 + y); const u8* q = &before[((size_t)y * W + x) * 4];
        if (now.r == q[0] && now.g == q[1] && now.b == q[2]) continue;      // not part of the sprite
        float r = now.r, g = now.g, b = now.b;
        auto mix = [&](float tr, float tg, float tb, float a) { r += (tr - r) * a; g += (tg - g) * a; b += (tb - b) * a; };
        if (st.wet > 0) { float a = 0.22f * fade(st.wet); mix(70, 130, 220, a); if (((x + y + (int)(frame / 8)) & 7) == 0) mix(210, 230, 255, 0.5f * a); }
        if (st.oiled > 0) { float a = 0.40f * fade(st.oiled); mix(38, 26, 16, a); if (((x * 3 + y) & 7) == 0) mix(150, 120, 80, 0.4f * a); }
        if (st.bloody > 0) { float a = 0.45f * fade(st.bloody); mix(160, 16, 24, a * (0.6f + 0.4f * hf01(X0 + x, Y0 + y))); }
        if (st.slimy > 0) { float a = 0.40f * fade(st.slimy); mix(120, 205, 100, a); }
        if (st.toxic > 0) { float a = 0.28f * fade(st.toxic); mix(130, 215, 60, a); }
        if (st.poisoned > 0) { float p = 0.12f + 0.12f * std::sin(frame * 0.18f); mix(110, 220, 60, p); }
        cv.put(X0 + x, Y0 + y, c8(r), c8(g), c8(b));
    }
    return tip;
}

// per-column bilinear tables (the view size is a compile-time constant, so build them once)
struct ColTables {
    int l0[VIEW_W], l1[VIEW_W]; float lt[VIEW_W];     // light map
    int b0[VIEW_W], b1[VIEW_W]; float bt[VIEW_W];     // bloom
    float vx2[VIEW_W];                                 // vignette term
    ColTables() {
        for (int x = 0; x < VIEW_W; ++x) {
            float fx = (x + 0.5f) / LS - 0.5f; int a = std::clamp((int)std::floor(fx), 0, LW - 1); l0[x] = a * 3; l1[x] = std::min(a + 1, LW - 1) * 3; lt[x] = std::clamp(fx - a, 0.f, 1.f);
            float gx = (x + 0.5f) / BS - 0.5f; int b = std::clamp((int)std::floor(gx), 0, BW - 1); b0[x] = b * 3; b1[x] = std::min(b + 1, BW - 1) * 3; bt[x] = std::clamp(gx - b, 0.f, 1.f);
            float vx = (x - VIEW_W * 0.5f) / (VIEW_W * 0.5f); vx2[x] = vx * vx;
        }
    }
};
static const ColTables CT;

// ------------------------------------------------------------------- enemies ----
static void draw_blob(Canvas& cv, int sx, int sy, float anim, bool hurt, bool burning) {
    float sq = 1.f + 0.14f * std::sin(anim * 6.f);
    float rx = 4.2f / sq, ry = 3.6f * sq;
    for (int y = -5; y <= 0; ++y) for (int x = -5; x <= 5; ++x) {
        float ex = x / rx, ey = (y + ry - 0.5f) / ry;
        if (ex * ex + ey * ey > 1.f) continue;
        float sh = 0.8f + 0.3f * (1.f - (ey * 0.5f + 0.5f));
        Color c{c8(105 * sh), c8(225 * sh), c8(90 * sh)};
        if (ey < -0.45f && ex < 0.2f) c = Color{190, 255, 160};
        if (hurt) c = Color{255, 255, 255}; else if (burning) c = Color{255, 160, 60};
        cv.put(sx + x, sy + y, c);
    }
    cv.put(sx - 2, sy - 3, Color{20, 40, 20}); cv.put(sx + 1, sy - 3, Color{20, 40, 20});
}
static void draw_bat(Canvas& cv, int sx, int sy, float anim, int facing, bool hurt) {
    Color body = hurt ? Color{255, 255, 255} : Color{86, 56, 110}, wing = hurt ? Color{255, 255, 255} : Color{60, 38, 84};
    int flap = (int)std::round(std::sin(anim * 20.f) * 2.f);
    for (int x = -1; x <= 1; ++x) for (int y = -3; y <= -2; ++y) cv.put(sx + x, sy + y, body);
    for (int i = 1; i <= 4; ++i) { cv.put(sx - 1 - i, sy - 3 - (flap * i) / 4, wing); cv.put(sx + 1 + i, sy - 3 - (flap * i) / 4, wing);
                                     cv.put(sx - 1 - i, sy - 2 - (flap * i) / 4, wing); cv.put(sx + 1 + i, sy - 2 - (flap * i) / 4, wing); }
    cv.put(sx + facing, sy - 3, Color{255, 60, 60});
    cv.put(sx - facing, sy - 3, Color{255, 60, 60});
}

// ------------------------------------------------------------------ the frame ----
void Game::render(Canvas& out) {
    auto t0 = std::chrono::steady_clock::now();
    if (!rs_) rs_ = std::make_shared<RenderState>();
    RenderState& R = *rs_;
    if (out.w != VIEW_W || out.h != VIEW_H) out.resize(VIEW_W, VIEW_H);
    const Grid& g = sim->grid(); const MaterialSystem& M = sim->materials();
    int ox = shake > 0.1f ? (int)std::round((rng_.unit() - 0.5f) * shake) : 0, oy = shake > 0.1f ? (int)std::round((rng_.unit() - 0.5f) * shake) : 0;
    const int cx = (int)std::floor(cam.x) + ox, cy = (int)std::floor(cam.y) + oy;
    const u32 fr = (u32)frame;
    std::fill(R.acc.begin(), R.acc.end(), 0.f);
    std::fill(R.emit.begin(), R.emit.end(), 0);
    std::fill(R.liq.begin(), R.liq.end(), 0);

    // ---- 1. world pixels + emissive accumulation -----------------------------------
    for (int y = 0; y < VIEW_H; ++y) {
        const int wy = cy + y; const int bm = biome_at(wy);
        for (int x = 0; x < VIEW_W; ++x) {
            const int wx = cx + x;
            if (!g.in_bounds(wx, wy)) { out.put(x, y, 6, 6, 8); continue; }
            const Cell& c = g.at(wx, wy);
            Color col; float glow = 0;
            if (c.material == MATERIAL_NONE) {
                col = background(x + (int)(cx * 0.45f) + 4096, y + (int)(cy * 0.45f) + 4096, bm);
            } else {
                const MaterialProps& mp = M[c.material];
                col = Renderer::pixel_color_at(c, M, fr, wx, wy);
                int bright = 0;
                MaterialId above = wy > 0 ? g.at(wx, wy - 1).material : 1;
                MaterialId below = wy + 1 < g.height() ? g.at(wx, wy + 1).material : 1;
                if (mp.type == CellType::Solid) {
                    if (above == MATERIAL_NONE) bright += 34;                 // lit top edge
                    if (below == MATERIAL_NONE) bright -= 22;                 // shadowed underside
                    if (wx > 0 && g.at(wx - 1, wy).material == MATERIAL_NONE) bright += 10;
                } else if (mp.type == CellType::Liquid) {
                    R.liq[y * VIEW_W + x] = 1;
                    if (above == MATERIAL_NONE) bright += 26 + (int)(14 * std::sin(wx * 0.35f + fr * 0.12f));   // shimmering surface
                    else {
                        bright += (int)(5 * std::sin(wx * 0.2f + wy * 0.3f + fr * 0.08f));
                        int depth = 0;                                   // deeper water is darker
                        for (int k = 1; k <= 8 && wy - k >= 0 && g.at(wx, wy - k).material == c.material; ++k) ++depth;
                        bright -= depth * 4;
                    }
                } else if (mp.type == CellType::Powder && above == MATERIAL_NONE) bright += 14;
                if (bright) col = Color{c8(col.r + bright), c8(col.g + bright), c8(col.b + bright)};
                if (mp.glow > 0 || mp.type == CellType::Fire || (c.flags & FLAG_ON_FIRE)) {
                    float gl = mp.glow;
                    if (mp.type == CellType::Fire) gl = 1.f; else if (c.flags & FLAG_ON_FIRE) gl = std::max(gl, 0.7f);
                    float fl = 0.8f + 0.2f * std::sin(fr * 0.3f + (c.variant & 31));
                    glow = gl * fl;
                    int li = (y / LS) * LW + (x / LS);
                    float k = glow * (1.f / (LS * LS)) * 3.4f;
                    R.acc[li * 3] += col.r / 255.f * k; R.acc[li * 3 + 1] += col.g / 255.f * k; R.acc[li * 3 + 2] += col.b / 255.f * k;
                }
            }
            out.put(x, y, col);
            R.emit[y * VIEW_W + x] = (u8)(glow * 255.f);
        }
    }
    // flying pixel particles (explosion debris, thrown liquids)
    for (const Particle& p : sim->particles()) {
        int x = (int)std::floor(p.pos.x) - cx, y = (int)std::floor(p.pos.y) - cy;
        if (!out.in(x, y)) continue;
        Cell tmp; tmp.material = p.material; tmp.variant = p.variant; if (p.on_fire) tmp.flags |= FLAG_ON_FIRE;
        Color col = Renderer::pixel_color(tmp, M, fr); out.put(x, y, col);
        if (p.on_fire || M[p.material].glow > 0) R.emit[y * VIEW_W + x] = 200;
    }

    // ---- 2. entities (before lighting, so they are lit) -------------------------------
    for (auto& e : enemies) {
        if (e.dead) continue;
        int sx = (int)std::floor(e.body->pos.x) - cx, sy = (int)std::floor(e.body->pos.y) - cy;
        if (sx < -20 || sx > VIEW_W + 20 || sy < -30 || sy > VIEW_H + 30) continue;
        bool hurt = e.hurt > 0;
        if (e.kind == EKind::Blob) draw_blob(out, sx, sy, e.anim, hurt, e.body->burning);
        else if (e.kind == EKind::Bat) draw_bat(out, sx, sy, e.anim, e.facing, hurt);
        else {
            Pose p; p.facing = e.facing; p.walk = e.anim * 8; p.moving = std::fabs(e.body->vel.x) > 5; p.time = e.anim;
            p.hurt = hurt ? 1.f : 0; p.burning = e.body->burning; p.aim_x = (float)e.facing; p.aim_y = 0.2f;
            if (e.kind == EKind::Zombie) { p.aim_y = 0; }
            StainView sv{e.body->wet, e.body->oiled, e.body->bloody, e.body->slimy, e.body->toxic, e.body->poisoned};
            draw_wizard_stained(out, sx, sy, e.look, p, sv, fr);
        }
        if (e.body->health < e.max_hp) {
            int w = 10, f = (int)std::round(w * std::max(0.f, e.body->health) / e.max_hp);
            for (int i = 0; i < w; ++i) out.put(sx - 5 + i, sy - (e.kind == EKind::Bat ? 10 : 22), i < f ? Color{210, 60, 60} : Color{50, 20, 20});
        }
    }
    Vec2f tip{0, 0};
    if (!player->dead) {
        int px = (int)std::floor(player->pos.x) - cx, py = (int)std::floor(player->pos.y) - cy;
        StainView sv{player->wet, player->oiled, player->bloody, player->slimy, player->toxic, player->poisoned};
        tip = draw_wizard_stained(out, px, py, look, pose, sv, fr);
    }

    // ---- 2b. liquid refraction: whatever is inside a liquid (and its own texture) wobbles -----
    {
        bool any_liquid = false; for (u8 v : R.liq) if (v) { any_liquid = true; break; }
        if (any_liquid) {
            R.snap = out.px;
            for (int y = 1; y < VIEW_H - 1; ++y) for (int x = 1; x < VIEW_W - 1; ++x) {
                if (!R.liq[y * VIEW_W + x]) continue;
                int dx = (int)std::lround(1.6f * std::sin(y * 0.45f + fr * 0.08f + x * 0.1f));
                int dy = (int)std::lround(0.9f * std::sin(x * 0.35f + fr * 0.06f));
                int sx = x + dx, sy = y + dy;
                if (sx < 0 || sy < 0 || sx >= VIEW_W || sy >= VIEW_H || !R.liq[sy * VIEW_W + sx]) continue;
                const u8* q = &R.snap[((size_t)sy * VIEW_W + sx) * 4]; u8* d = &out.px[((size_t)y * VIEW_W + x) * 4];
                d[0] = q[0]; d[1] = q[1]; d[2] = q[2];
            }
        }
    }

    // ---- 3. light propagation (recomputed every other frame: it changes smoothly and is only 4px resolution)
    if ((frame & 1) == 0 || !R.lit_valid) {
    auto sample_solid = [&](int wx, int wy) {
        if (!g.in_bounds(wx, wy)) return true;
        const Cell& c = g.at(wx, wy);
        return c.material != MATERIAL_NONE && (M[c.material].type == CellType::Solid || (c.flags & FLAG_BODY));
    };
    for (int ly = 0; ly < LH; ++ly) for (int lx = 0; lx < LW; ++lx)
        R.opaque[ly * LW + lx] = sample_solid(cx + lx * LS + LS / 2, cy + ly * LS + LS / 2) ? 1 : 0;
    for (float& v : R.acc) v = std::min(v, 1.7f);
    R.A = R.acc;
    auto inject = [&](Vec2f wp, float r, float gg, float b, float radius, float fade) {
        float sx = (wp.x - cx) / LS, sy = (wp.y - cy) / LS;
        if (sx < -radius / LS - 2 || sy < -radius / LS - 2 || sx > LW + radius / LS + 2 || sy > LH + radius / LS + 2) return;
        int lx = std::clamp((int)sx, 0, LW - 1), ly = std::clamp((int)sy, 0, LH - 1);
        float n = std::min(radius / LS, 24.f), amp = 0.12f * std::exp(n * 0.0891f) * fade;
        int idx = (ly * LW + lx) * 3;
        R.A[idx] = std::max(R.A[idx], amp * r / 255.f); R.A[idx + 1] = std::max(R.A[idx + 1], amp * gg / 255.f); R.A[idx + 2] = std::max(R.A[idx + 2], amp * b / 255.f);
        R.opaque[ly * LW + lx] = 0;
    };
    for (const Light& l : lights) inject(l.pos, l.r, l.g, l.b, l.radius, l.life > 0 ? std::min(1.f, l.life / l.max_life * 1.5f) : 1.f);
    for (const Projectile& p : projectiles) inject(p.pos, p.r, p.g, p.b, 30, 1.f);
    constexpr float DEC = 0.915f, DIAG = 0.915f * 0.9f;
    for (int it = 0; it < 24; ++it) {
        for (int ly = 0; ly < LH; ++ly) for (int lx = 0; lx < LW; ++lx) {
            int i = ly * LW + lx; float* b = &R.B[i * 3]; const float* a = &R.A[i * 3];
            if (R.opaque[i]) { b[0] = a[0]; b[1] = a[1]; b[2] = a[2]; continue; }
            float m0 = a[0], m1 = a[1], m2 = a[2];
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                int nx = lx + dx, ny = ly + dy; if (nx < 0 || ny < 0 || nx >= LW || ny >= LH) continue;
                int ni = ny * LW + nx; if (R.opaque[ni]) continue;
                float d = (dx && dy) ? DIAG : DEC; const float* n = &R.A[ni * 3];
                m0 = std::max(m0, n[0] * d); m1 = std::max(m1, n[1] * d); m2 = std::max(m2, n[2] * d);
            }
            b[0] = m0; b[1] = m1; b[2] = m2;
        }
        R.A.swap(R.B);
    }
    // walls pick up a little light from the open cells next to them
    for (int ly = 0; ly < LH; ++ly) for (int lx = 0; lx < LW; ++lx) {
        int i = ly * LW + lx; if (!R.opaque[i]) continue;
        float m0 = 0, m1 = 0, m2 = 0;
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            int nx = lx + dx, ny = ly + dy; if (nx < 0 || ny < 0 || nx >= LW || ny >= LH) continue;
            int ni = ny * LW + nx; if (R.opaque[ni]) continue;
            m0 = std::max(m0, R.A[ni * 3]); m1 = std::max(m1, R.A[ni * 3 + 1]); m2 = std::max(m2, R.A[ni * 3 + 2]);
        }
        R.A[i * 3] = std::max(R.A[i * 3], m0 * 0.62f); R.A[i * 3 + 1] = std::max(R.A[i * 3 + 1], m1 * 0.62f); R.A[i * 3 + 2] = std::max(R.A[i * 3 + 2], m2 * 0.62f);
    }
    R.lit_valid = true;
    }

    // ---- 4. apply lighting ---------------------------------------------------------------
    static const float AMB[5][3] = {{0.30f, 0.25f, 0.23f}, {0.24f, 0.29f, 0.36f}, {0.20f, 0.30f, 0.27f}, {0.33f, 0.21f, 0.18f}, {0.25f, 0.21f, 0.34f}};
    const int bcen = biome_at(cy + VIEW_H / 2); const float depth = std::min(1.f, std::max(0.f, (cy + VIEW_H / 2 - spawn.y) / (float)cfg.world_h));
    const float amb_scale = 1.45f - 0.35f * depth;
    for (int y = 0; y < VIEW_H; ++y) {
        float fy = (y + 0.5f) / LS - 0.5f; int y0 = std::clamp((int)std::floor(fy), 0, LH - 1), y1 = std::min(y0 + 1, LH - 1); float ty = std::clamp(fy - y0, 0.f, 1.f);
        const float* r0 = &R.A[(size_t)y0 * LW * 3]; const float* r1 = &R.A[(size_t)y1 * LW * 3];
        const u8* em_row = &R.emit[y * VIEW_W]; u8* prow = &out.px[(size_t)y * VIEW_W * 4];
        for (int x = 0; x < VIEW_W; ++x) {
            const int a0 = CT.l0[x], a1 = CT.l1[x]; const float tx = CT.lt[x];
            u8* p = prow + x * 4; const float em = em_row[x] * (1.f / 255.f);
            for (int k = 0; k < 3; ++k) {
                float a = r0[a0 + k] + (r0[a1 + k] - r0[a0 + k]) * tx, b = r1[a0 + k] + (r1[a1 + k] - r1[a0 + k]) * tx;
                float m = AMB[bcen][k] * amb_scale + a + (b - a) * ty;
                m = m < 1.f ? m : 1.f + (m - 1.f) * 0.3f;
                if (em > 0) m = std::max(m, 0.9f + em * 0.55f);   // emissive pixels are always bright
                p[k] = c8(p[k] * m);
            }
        }
    }

    // ---- 4b. shockwave refraction: explosion rings bend the picture ------------------------------
    if (!rings.empty()) {
        R.snap = out.px;
        for (const Ring& r : rings) {
            float a = std::clamp(r.life / r.max_life, 0.f, 1.f); float hw = 3.f + 6.f * a, str = 3.2f * a;
            int rcx = (int)(r.pos.x - cx), rcy = (int)(r.pos.y - cy), R2 = (int)(r.radius + hw) + 1;
            for (int y = std::max(0, rcy - R2); y <= std::min(VIEW_H - 1, rcy + R2); ++y)
                for (int x = std::max(0, rcx - R2); x <= std::min(VIEW_W - 1, rcx + R2); ++x) {
                    float dx = (float)(x - rcx), dy = (float)(y - rcy); float d = std::sqrt(dx * dx + dy * dy);
                    float off = std::fabs(d - r.radius); if (off > hw || d < 0.5f) continue;
                    float k = (1.f - off / hw) * str; int sx = x - (int)std::lround(dx / d * k), sy = y - (int)std::lround(dy / d * k);
                    if (sx < 0 || sy < 0 || sx >= VIEW_W || sy >= VIEW_H) continue;
                    const u8* q = &R.snap[((size_t)sy * VIEW_W + sx) * 4]; u8* dd = &out.px[((size_t)y * VIEW_W + x) * 4];
                    dd[0] = q[0]; dd[1] = q[1]; dd[2] = q[2];
                }
        }
    }

    // ---- 5. additive effects (fx particles, projectile cores, rings) ------------------------
    for (const FxParticle& f : fx) {
        int x = (int)std::floor(f.pos.x) - cx, y = (int)std::floor(f.pos.y) - cy;
        float a = std::clamp(f.life / f.max_life * 1.6f, 0.f, 1.f);
        out.add(x, y, f.r * a, f.g * a, f.b * a);
    }
    for (const Projectile& p : projectiles) {
        int x = (int)std::floor(p.pos.x) - cx, y = (int)std::floor(p.pos.y) - cy;
        if (is_bomb_spell(p.shot.spell)) {
            bool blink = p.fuse >= 0 && std::fmod(p.fuse, 0.3f) < 0.12f;
            for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) if (dx * dx + dy * dy <= 5) out.put(x + dx, y + dy, blink ? Color{255, 110, 90} : Color{50, 50, 58});
            out.put(x + 1, y - 3, Color{255, 220, 120});
            continue;
        }
        out.add(x, y, 255, 255, 255); out.add(x + 1, y, 220, 220, 220); out.add(x, y + 1, 220, 220, 220); out.add(x - 1, y, p.r, p.g, p.b); out.add(x, y - 1, p.r, p.g, p.b);
        out.add(x + 1, y + 1, p.r * 0.6f, p.g * 0.6f, p.b * 0.6f);
    }
    for (const Ring& r : rings) {
        float a = r.life / r.max_life;
        int steps = (int)(r.radius * 5);
        for (int i = 0; i < steps; ++i) {
            float ang = i * 6.2831853f / steps;
            out.add((int)(r.pos.x - cx + std::cos(ang) * r.radius), (int)(r.pos.y - cy + std::sin(ang) * r.radius), r.r * a * 0.9f, r.g * a * 0.9f, r.b * a * 0.9f);
        }
    }
    if (!player->dead && !customizing) {   // glowing wand tip
        Color mc = PlayerLook::magic_c(look.magic); int tx = (int)tip.x, ty = (int)tip.y;
        float pulse = 0.7f + 0.3f * std::sin(frame * 0.2f);
        out.add(tx, ty, mc.r * pulse, mc.g * pulse, mc.b * pulse);
        out.add(tx + 1, ty, mc.r * 0.35f, mc.g * 0.35f, mc.b * 0.35f); out.add(tx - 1, ty, mc.r * 0.35f, mc.g * 0.35f, mc.b * 0.35f);
        out.add(tx, ty + 1, mc.r * 0.35f, mc.g * 0.35f, mc.b * 0.35f); out.add(tx, ty - 1, mc.r * 0.35f, mc.g * 0.35f, mc.b * 0.35f);
    }

    // ---- 6. bloom --------------------------------------------------------------------------------
    for (int by = 0; by < BH; ++by) for (int bx = 0; bx < BW; ++bx) {
        float s0 = 0, s1 = 0, s2 = 0;
        for (int dy = 0; dy < BS; ++dy) for (int dx = 0; dx < BS; ++dx) {
            int x = bx * BS + dx, y = by * BS + dy; if (x >= VIEW_W || y >= VIEW_H) continue;
            const u8* p = &out.px[((size_t)y * VIEW_W + x) * 4];
            s0 += std::max(0.f, p[0] - 150.f); s1 += std::max(0.f, p[1] - 150.f); s2 += std::max(0.f, p[2] - 150.f);
        }
        float k = 1.f / (BS * BS) * 1.7f;
        R.bl[(by * BW + bx) * 3] = s0 * k; R.bl[(by * BW + bx) * 3 + 1] = s1 * k; R.bl[(by * BW + bx) * 3 + 2] = s2 * k;
    }
    for (int pass = 0; pass < 2; ++pass) {
        for (int by = 0; by < BH; ++by) for (int bx = 0; bx < BW; ++bx) for (int k = 0; k < 3; ++k) {
            float s = 0; for (int d = -2; d <= 2; ++d) s += R.bl[(by * BW + std::clamp(bx + d, 0, BW - 1)) * 3 + k];
            R.bl2[(by * BW + bx) * 3 + k] = s * 0.2f;
        }
        for (int by = 0; by < BH; ++by) for (int bx = 0; bx < BW; ++bx) for (int k = 0; k < 3; ++k) {
            float s = 0; for (int d = -2; d <= 2; ++d) s += R.bl2[(std::clamp(by + d, 0, BH - 1) * BW + bx) * 3 + k];
            R.bl[(by * BW + bx) * 3 + k] = s * 0.2f;
        }
    }
    // ---- 7. composite bloom + post (vignette, flashes) ------------------------------------------
    const float dead_k = player->dead ? 1.f : 0.f;
    for (int y = 0; y < VIEW_H; ++y) {
        float fy = (y + 0.5f) / BS - 0.5f; int y0 = std::clamp((int)std::floor(fy), 0, BH - 1), y1 = std::min(y0 + 1, BH - 1); float ty = std::clamp(fy - y0, 0.f, 1.f);
        const float* r0 = &R.bl[(size_t)y0 * BW * 3]; const float* r1 = &R.bl[(size_t)y1 * BW * 3];
        float vy = (y - VIEW_H * 0.5f) / (VIEW_H * 0.5f); const float vy2 = vy * vy;
        u8* prow = &out.px[(size_t)y * VIEW_W * 4];
        for (int x = 0; x < VIEW_W; ++x) {
            const int a0 = CT.b0[x], a1 = CT.b1[x]; const float tx = CT.bt[x];
            float vig = 1.f - 0.30f * (CT.vx2[x] * 0.6f + vy2);
            u8* p = prow + x * 4; float col[3];
            for (int k = 0; k < 3; ++k) {
                float a = r0[a0 + k] + (r0[a1 + k] - r0[a0 + k]) * tx, b = r1[a0 + k] + (r1[a1 + k] - r1[a0 + k]) * tx;
                col[k] = (p[k] + (a + (b - a) * ty) * 0.95f) * vig;
            }
            const float edge = CT.vx2[x] + vy2;
            col[0] += flash * 150.f + hurt_flash * 60.f * edge; col[1] += flash * 140.f; col[2] += flash * 120.f;
            if (dead_k > 0) { float l = col[0] * 0.3f + col[1] * 0.5f + col[2] * 0.2f; col[0] = l * 1.1f; col[1] = l * 0.55f; col[2] = l * 0.55f; }
            // final pass: filmic grade (gamma + gentle S-curve), 4x4 ordered dither and animated film grain
            static const float BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
            const float dith = (BAYER[(y & 3) * 4 + (x & 3)] - 7.5f) * 0.22f;
            const float grain = ((int)(hash2(x + (int)(fr % 97u) * 31, y + (int)(fr % 89u) * 17) & 15u) - 7.5f) * 0.38f;
            for (int k = 0; k < 3; ++k) {
                float v = std::clamp(col[k], 0.f, 255.f) * (1.f / 255.f);
                v = std::pow(v, 0.93f); v = v + (v - 0.5f) * (1.f - std::fabs(v - 0.5f) * 2.f) * 0.10f;   // gamma + S-curve
                p[k] = c8(v * 255.f + dith + grain);
            }
        }
    }

    // ---- 8. HUD ---------------------------------------------------------------------------------------
    auto bar = [&](int x, int y, int w, int h, float f, Color fill, Color back) {
        for (int j = -1; j <= h; ++j) for (int i = -1; i <= w; ++i) out.put(x + i, y + j, (i < 0 || j < 0 || i == w || j == h) ? Color{10, 8, 14} : back);
        int n = (int)std::round(w * std::clamp(f, 0.f, 1.f));
        for (int j = 0; j < h; ++j) for (int i = 0; i < n; ++i) out.put(x + i, y + j, j == 0 ? Color{c8(fill.r + 40), c8(fill.g + 40), c8(fill.b + 40)} : fill);
    };
    if (!customizing) {
        const CharacterConfig& pc = player->config();
        draw_text(out, 6, 5, "HP", {255, 130, 130});
        bar(18, 5, 70, 5, player->health / pc.max_health, {210, 50, 56}, {60, 18, 24});
        draw_text(out, 92, 5, std::to_string((int)std::max(0.f, std::ceil(player->health))), {235, 235, 235});
        draw_text(out, 6, 14, "FLY", {160, 230, 255});
        bar(18, 14, 52, 3, player->levitation / pc.levitation_max, {90, 200, 240}, {20, 46, 60});
        if (player->head_under_liquid || player->breath < pc.breath_max - 0.01f) {
            draw_text(out, 6, 22, "AIR", {160, 190, 255});
            bar(18, 22, 52, 3, player->breath / pc.breath_max, {70, 120, 230}, {16, 26, 60});
        }
        for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) out.put(7 + i, 31 + j, (i + j) % 3 ? Color{245, 205, 80} : Color{255, 235, 140});
        draw_text(out, 14, 31, std::to_string(gold), {250, 220, 110});
        {   // active stains / statuses with seconds left
            struct St { const char* n; float t; Color c; };
            St sts[] = {{"WET", player->wet, {120, 170, 255}}, {"OILED", player->oiled, {190, 150, 100}}, {"BLOODY", player->bloody, {230, 80, 90}},
                        {"SLIMY", player->slimy, {150, 230, 120}}, {"TOXIC", player->toxic, {170, 230, 80}}, {"POISON", player->poisoned, {150, 240, 70}},
                        {"BURNING", player->burning ? player->burn_time : 0.f, {255, 150, 60}}, {"HASTE", player->hasted, {255, 190, 80}}};
            int sy = 40; for (const St& s2 : sts) if (s2.t > 0) { draw_text(out, 6, sy, std::string(s2.n) + " " + std::to_string((int)std::ceil(s2.t)), s2.c); sy += 8; }
        }
        std::string where = std::string(biome_name((int)player->pos.y)) + " " + std::to_string(std::max(0, (int)((player->pos.y - spawn.y) * 0.1f))) + "M";
        draw_text(out, VIEW_W - text_width(where) - 6, 5, where, {200, 200, 215});

        // wands
        Wand& w = wands[cur_wand];
        int bx = VIEW_W / 2 - 62, by = VIEW_H - 40;
        for (int i = 0; i < (int)wands.size(); ++i) {
            Color cc = i == cur_wand ? Color{255, 235, 160} : Color{110, 110, 124};
            draw_text(out, bx - 28 + i * 8, by - 11, std::to_string(i + 1), cc);
        }
        draw_text(out, bx, by - 11, w.name + (w.shuffle ? " SHUFFLE" : ""), {225, 225, 235});
        bar(bx, by - 3, 124, 3, w.mana / w.mana_max, {80, 130, 255}, {18, 24, 56});
        for (int i = 0; i < w.capacity; ++i) {
            SpellId sp = w.slots[i]; const SpellDef& d = spell_def(sp);
            int sx = bx + i * 12;
            bool next = !w.order.empty() && i == (w.order.size() > (size_t)w.next ? w.order[w.next] : -1);
            for (int j = 0; j < 11; ++j) for (int k = 0; k < 11; ++k)
                out.put(sx + k, by + 2 + j, (j == 0 || k == 0 || j == 10 || k == 10) ? (next ? Color{255, 235, 150} : Color{28, 24, 36}) : (d.modifier ? Color{32, 36, 52} : Color{30, 26, 40}));
            if (sp != SP_NONE) {
                for (int j = 2; j < 9; ++j) for (int k = 2; k < 9; ++k) out.put(sx + k, by + 2 + j, Color{(u8)(d.color.r * 0.28f), (u8)(d.color.g * 0.28f), (u8)(d.color.b * 0.28f)});
                draw_text(out, sx + 4, by + 6, std::string(1, d.letter), d.color);
            }
        }
        if (w.recharge_t > 0) draw_text(out, bx + w.capacity * 12 + 4, by + 5, "RELOAD", {255, 160, 110});
        if (build_mode) {
            const MaterialSystem& BM = sim->materials();
            if (build_state == 1) {                                         // Minecraft-style hotbar + snapped cursor
                const int sw = 12, x0 = VIEW_W / 2 - (BUILD_COUNT * sw) / 2, y0 = VIEW_H - 84;
                for (int i = 0; i < BUILD_COUNT; ++i) {
                    MaterialId bid = BM.find_by_name(BUILD_MATS[i]); Color bc = BM[bid].color;
                    bool on = i == build_mat, empty = inv[bid] <= 0;
                    for (int j = 0; j < sw - 1; ++j) for (int k = 0; k < sw - 1; ++k) {
                        bool edge = j == 0 || k == 0 || j == sw - 2 || k == sw - 2;
                        Color c = edge ? (on ? Color{255, 220, 120} : Color{58, 52, 70}) : (empty ? Color{(u8)(bc.r / 4), (u8)(bc.g / 4), (u8)(bc.b / 4)} : bc);
                        out.put(x0 + i * sw + k, y0 + j, c);
                    }
                }
                MaterialId sid = BM.find_by_name(BUILD_MATS[build_mat]);
                std::string s = std::string(BUILD_MATS[build_mat]) + " x" + std::to_string(inv[sid] / (BLOCK * BLOCK));
                draw_text(out, VIEW_W / 2 - text_width(s) / 2, y0 + sw + 2, s, {255, 220, 120});
                const float mwx = prev_.mx + (int)cx, mwy = prev_.my + (int)cy;
                int bx = ((int)std::floor(mwx / BLOCK)) * BLOCK - (int)cx, by = ((int)std::floor(mwy / BLOCK)) * BLOCK - (int)cy;
                bool ok = in_reach(bx + (int)cx, by + (int)cy); Color oc = ok ? Color{140, 255, 150} : Color{255, 90, 90};
                for (int d = 0; d <= BLOCK; ++d) { out.put(bx + d, by, oc); out.put(bx + d, by + BLOCK, oc); out.put(bx, by + d, oc); out.put(bx + BLOCK, by + d, oc); }
            } else {
                const MaterialProps& cp = BM[(MaterialId)creative_mat];
                std::string s = "CREATIVE " + cp.name + "  " + std::to_string(creative_mat) + "/" + std::to_string(BM.count() - 1);
                draw_text(out, VIEW_W / 2 - text_width(s) / 2, VIEW_H - 14, s, {255, 220, 120});
                for (int j = 0; j < 8; ++j) for (int k = 0; k < 8; ++k) out.put(VIEW_W / 2 - text_width(s) / 2 - 12 + k, VIEW_H - 16 + j, (j == 0 || k == 0 || j == 7 || k == 7) ? Color{255, 220, 120} : Color{cp.color.r, cp.color.g, cp.color.b});
            }
        }
        if (toast_t > 0) draw_text(out, VIEW_W / 2 - text_width(toast) / 2, 28, toast, {235, 235, 245});
        if (show_debug) {
            const SimStats& st = sim->stats();
            draw_text(out, 70, 44, "SIM " + std::to_string((int)ms_sim) + "MS  RENDER " + std::to_string((int)ms_render) + "MS", {170, 255, 170});
            draw_text(out, 70, 52, "CHUNKS " + std::to_string(st.active_chunks) + " CELLS " + std::to_string(st.cells_updated), {170, 255, 170});
            draw_text(out, 70, 60, "ENEMIES " + std::to_string(enemies.size()) + " FX " + std::to_string(fx.size()) + " PARTICLES " + std::to_string(st.particles), {170, 255, 170});
        }
        // crosshair
        int mx = prev_.mx, my = prev_.my;
        for (int d = 2; d <= 4; ++d) { out.put(mx + d, my, 255, 255, 255); out.put(mx - d, my, 255, 255, 255); out.put(mx, my + d, 255, 255, 255); out.put(mx, my - d, 255, 255, 255); }
        out.put(mx, my, 255, 80, 80);
    } else {
        // ---- character customizer ------------------------------------------------------------------------
        for (size_t i = 0; i < out.px.size(); i += 4) { out.px[i] = (u8)(out.px[i] * 0.25f); out.px[i + 1] = (u8)(out.px[i + 1] * 0.25f); out.px[i + 2] = (u8)(out.px[i + 2] * 0.3f); }
        const int PX = 60, PY = 30, PW = VIEW_W - 120, PH = VIEW_H - 60;
        for (int y = 0; y < PH; ++y) for (int x = 0; x < PW; ++x) out.put(PX + x, PY + y, (x < 1 || y < 1 || x >= PW - 1 || y >= PH - 1) ? Color{120, 100, 160} : Color{22, 18, 34});
        draw_text(out, PX + PW / 2 - text_width("CHARACTER", 2) / 2, PY + 8, "CHARACTER", {235, 225, 255}, 2);
        // big preview: draw at native size on a scratch canvas, then scale up 7x
        Canvas tmp; tmp.resize(32, 34);
        for (int y = 0; y < 34; ++y) for (int x = 0; x < 32; ++x) { bool chk = ((x / 4 + y / 4) & 1); tmp.put(x, y, chk ? Color{34, 28, 48} : Color{28, 22, 40}); }
        Pose p = pose; p.facing = 1; p.aim_x = 1; p.aim_y = -0.15f; p.moving = true; p.hurt = 0; p.burning = false;
        Vec2f tp = draw_wizard(tmp, 14, 30, look, p);
        Color mc = PlayerLook::magic_c(look.magic); tmp.put((int)tp.x, (int)tp.y, mc);
        const int S = 5, ax = PX + 50, ay = PY + 38;
        for (int y = 0; y < 34; ++y) for (int x = 0; x < 32; ++x) { Color c = tmp.get(x, y); for (int j = 0; j < S; ++j) for (int i = 0; i < S; ++i) out.put(ax + x * S + i, ay + y * S + j, c); }
        static const char* HAT[] = {"WIZARD", "HOOD", "CAP", "CROWN", "HORNED", "BARE", "FLOPPY"};
        static const char* BEARD[] = {"NONE", "SHORT", "LONG", "BRAID"};
        static const char* STYLE[] = {"PLAIN", "STRIPED", "STARRY"};
        struct Row { const char* name; std::string val; Color sw; bool swatch; };
        Row rows[10] = {
            {"HAT", HAT[look.hat], {}, false}, {"HAT COLOR", "", PlayerLook::cloth(look.hat_col), true},
            {"ROBE", "", PlayerLook::cloth(look.robe), true}, {"ROBE STYLE", STYLE[look.robe_style], {}, false},
            {"TRIM", "", PlayerLook::cloth(look.trim), true}, {"SKIN", "", PlayerLook::skin_c(look.skin), true},
            {"HAIR", "", PlayerLook::hair_c(look.hair), true}, {"BEARD", BEARD[look.beard], {}, false},
            {"BOOTS", "", PlayerLook::cloth(look.boots), true}, {"MAGIC", "", PlayerLook::magic_c(look.magic), true}};
        for (int i = 0; i < 10; ++i) {
            int ry = PY + 38 + i * 15, rx = PX + 270;
            bool sel = i == custom_field;
            if (sel) for (int y = -3; y < 11; ++y) for (int x = -6; x < 150; ++x) out.put(rx + x, ry + y, Color{54, 42, 84});
            draw_text(out, rx, ry, rows[i].name, sel ? Color{255, 240, 170} : Color{170, 160, 195});
            if (sel) { draw_text(out, rx + 70, ry, "<", {255, 240, 170}); draw_text(out, rx + 134, ry, ">", {255, 240, 170}); }
            if (rows[i].swatch) { for (int y = 0; y < 7; ++y) for (int x = 0; x < 50; ++x) out.put(rx + 79 + x, ry - 1 + y, (x == 0 || y == 0 || x == 49 || y == 6) ? Color{10, 8, 14} : rows[i].sw); }
            else draw_text(out, rx + 80, ry, rows[i].val, {235, 235, 245});
        }
        std::string foot = "UP DOWN SELECT  LEFT RIGHT CHANGE  G RANDOM  TAB CLOSE";
        draw_text(out, PX + PW / 2 - text_width(foot) / 2, PY + PH - 12, foot, {160, 150, 190});
    }
    auto t1 = std::chrono::steady_clock::now();
    ms_render = ms_render * 0.9f + 0.1f * std::chrono::duration<float, std::milli>(t1 - t0).count();
}

} // namespace vampphysics::play
