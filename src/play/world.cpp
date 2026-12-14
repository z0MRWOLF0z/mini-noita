#include "vampphysics/play/play.h"
#include <algorithm>
#include <cmath>
#include <deque>

namespace vampphysics::play {

// ------------------------------------------------------------------- noise ----
static u32 hash2(int x, int y, u32 s) {
    u32 h = (u32)x * 374761393u + (u32)y * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16);
}
static float vnoise(float x, float y, u32 s) {
    int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    auto r = [&](int a, int b) { return (hash2(xi + a, yi + b, s) & 0xFFFF) / 65535.f; };
    float a = r(0, 0) + (r(1, 0) - r(0, 0)) * fx, b = r(0, 1) + (r(1, 1) - r(0, 1)) * fx;
    return a + (b - a) * fy;
}
static float fbm(float x, float y, u32 s, int oct = 4) {
    float v = 0, amp = 0.5f, sum = 0;
    for (int i = 0; i < oct; ++i) { v += amp * vnoise(x, y, s + i * 131); sum += amp; x *= 2.03f; y *= 2.03f; amp *= 0.5f; }
    return v / sum;
}

// ---------------------------------------------------------------- biomes -----
int Game::biome_at(int y) const { return std::clamp(y * 5 / std::max(1, cfg.world_h), 0, 4); }
const char* Game::biome_name(int y) const {
    static const char* N[] = {"COAL PITS", "SNOWY DEPTHS", "FUNGAL CAVERNS", "HIISI BASE", "THE VAULT"};
    return N[biome_at(y)];
}

static void register_extra_materials(MaterialSystem& M) {
    auto C = [](int r, int g, int b, int a = 255) { return Color{(u8)r, (u8)g, (u8)b, (u8)a}; };
    auto solid = [&](const char* name, Color col, int var, f32 glow, i32 dur, u32 tags = TAG_CORRODIBLE) {
        MaterialProps p; p.name = name; p.type = CellType::Solid; p.color = col; p.density = 10; p.durability = dur;
        p.hp = 1000; p.tags = tags; p.glow = glow; p.color_variation = (u8)var; M.register_material(p);
    };
    // biome rocks: same behaviour as "rock", different look
    solid("rock_coal", C(70, 66, 78), 20, 0, 4);
    solid("rock_ice", C(110, 130, 160), 18, 0, 4);
    solid("rock_moss", C(70, 96, 74), 22, 0, 4);
    solid("rock_hot", C(120, 74, 66), 20, 0, 4);
    solid("rock_void", C(78, 66, 110), 16, 0, 5);
    // light sources / decoration
    solid("lantern", C(255, 196, 96), 34, 1.0f, 2, TAG_NONE);
    solid("fungus", C(70, 220, 200), 30, 0.9f, 1, TAG_ORGANIC | TAG_CORRODIBLE);
    solid("crystal", C(160, 126, 255), 28, 0.8f, 3, TAG_NONE);
    // "slime" now ships with the core material set (wiki density 5.0, slows + stains), so only
    // register the old game-specific version if a custom material set lacks it.
    if (M.find_by_name("slime") == MATERIAL_NONE) {
        MaterialProps p;
        p.name = "slime"; p.type = CellType::Liquid; p.color = C(120, 235, 90, 225); p.density = 3.3f; p.flow_distance = 4;
        p.stickyness = 0.5f; p.glow = 0.55f; p.color_variation = 16; p.tags = TAG_EXTINGUISH; M.register_material(p);
    }
    MaterialId sl = M.find_by_name("sludge"); M.mutable_props(sl).glow = 0.35f;
    MaterialId au = M.find_by_name("gold"); M.mutable_props(au).glow = 0.12f;
    M.finalize();
}

struct WorldBuilder {
    Game& g; Simulation& sim; MaterialSystem& M; Rng rng; int W, H; u32 seed;
    MaterialId rock, rock_b[5], bedrock, brick, wood, lantern, fungus, crystal, water, oil, acid, lava, sludge, slime, cryo,
               sand, gunpowder, gold, snow, soil, methane, coal, ice, metal, brickwork;
    WorldBuilder(Game& game) : g(game), sim(*game.sim), M(game.sim->materials()), rng(game.cfg.seed * 7 + 1),
                               W(game.cfg.world_w), H(game.cfg.world_h), seed(game.cfg.seed) {
        auto id = [&](const char* n) { return M.find_by_name(n); };
        rock = id("rock"); bedrock = id("bedrock"); brick = id("brick"); wood = id("wood"); lantern = id("lantern");
        fungus = id("fungus"); crystal = id("crystal"); water = id("water"); oil = id("oil"); acid = id("acid"); lava = id("lava");
        sludge = id("sludge"); slime = id("slime"); cryo = id("cryo"); sand = id("sand"); gunpowder = id("gunpowder");
        gold = id("gold"); snow = id("snow"); soil = id("soil"); methane = id("methane"); coal = id("coal"); ice = id("ice");
        metal = id("metal"); brickwork = id("brickwork");
        rock_b[0] = id("rock_coal"); rock_b[1] = id("rock_ice"); rock_b[2] = id("rock_moss"); rock_b[3] = id("rock_hot"); rock_b[4] = id("rock_void");
    }
    bool air(int x, int y) const { return sim.grid().in_bounds(x, y) && sim.grid().cell(x, y).material == MATERIAL_NONE; }
    bool solid_at(int x, int y) const {
        if (!sim.grid().in_bounds(x, y)) return true;
        MaterialId m = sim.grid().cell(x, y).material; return m != MATERIAL_NONE && M[m].type == CellType::Solid;
    }
    void set(int x, int y, MaterialId m) { if (sim.grid().in_bounds(x, y)) sim.grid().at(x, y) = sim.make_cell(m); }
    void carve_disc(int cx, int cy, int r) {
        for (int y = cy - r; y <= cy + r; ++y) for (int x = cx - r; x <= cx + r; ++x)
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r && x > 8 && x < W - 9 && y > 8 && y < H - 9) set(x, y, MATERIAL_NONE);
    }

    void terrain() {
        for (int y = 0; y < H; ++y) {
            int b = g.biome_at(y);
            for (int x = 0; x < W; ++x) {
                float n1 = fbm(x / 22.f, y / 22.f, seed + 1), n2 = fbm(x / 8.f, y / 8.f, seed + 2, 2);
                MaterialId m = rock_b[b];
                if (b == 0 && n1 > 0.64f && n2 > 0.5f) m = coal;
                if (b == 0 && n1 < 0.27f) m = rock;
                if (b == 1 && n1 > 0.62f) m = ice;
                if (b == 2 && n1 < 0.22f) m = rock;
                if (b == 3 && n1 > 0.66f && n2 > 0.5f) m = brickwork;
                if (b == 4 && n1 > 0.58f && n2 > 0.55f) m = metal;
                if (b == 4 && n1 < 0.25f) m = brickwork;
                float cv = 0.62f * fbm(x / 58.f, y / 36.f, seed + 10, 4) + 0.38f * fbm(x / 18.f, y / 13.f, seed + 11, 2);
                float thr = 0.445f - (b == 4 ? 0.015f : 0.f);
                bool cave = cv < thr;
                set(x, y, cave ? MATERIAL_NONE : m);
            }
        }
        // bedrock frame
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
            if (x < 8 || x >= W - 8 || y < 8 || y >= H - 8) set(x, y, bedrock);
    }

    void shafts() {
        // winding vertical shafts so every biome can be reached by walking / levitating
        for (int k = 0; k < 5; ++k) {
            float x = (float)g.spawn.x + (k - 2) * 160 + rng.range(-30, 30);
            float y = 100, dx = 0;
            while (y < H - 16) {
                dx += (rng.unit() - 0.5f) * 0.7f; dx = std::clamp(dx, -1.4f, 1.4f);
                x += dx; y += 1.6f;
                if (x < 30) { x = 30; dx = 0.6f; } if (x > W - 30) { x = (float)W - 30; dx = -0.6f; }
                carve_disc((int)x, (int)y, 5 + (int)(2 * vnoise(y / 20.f, k, seed)));
            }
        }
        // side tunnels
        for (int k = 0; k < 24; ++k) {
            float x = (float)rng.range(40, W - 40), y = (float)rng.range(140, H - 40);
            float dir = rng.chance(0.5f) ? 1.f : -1.f, dy = 0; int len = rng.range(60, 220);
            for (int i = 0; i < len; ++i) {
                dy += (rng.unit() - 0.5f) * 0.4f; dy = std::clamp(dy, -0.8f, 0.8f);
                x += dir * 1.4f; y += dy; carve_disc((int)x, (int)y, 4);
            }
        }
    }

    // find a standing spot: air cell with solid below and headroom
    bool floor_spot(Vec2i& out, int y0, int y1) {
        for (int tries = 0; tries < 400; ++tries) {
            int x = rng.range(20, W - 20), y = rng.range(std::max(12, y0), std::min(H - 12, y1));
            if (!air(x, y)) continue;
            int d = 0; while (d < 40 && air(x, y + d + 1)) ++d;
            if (d >= 40 || !solid_at(x, y + d + 1)) continue;
            int fy = y + d;
            bool head = true; for (int h = 0; h < 18 && head; ++h) head = air(x, fy - h) && air(x + 3, fy - h) && air(x - 3, fy - h);
            if (!head) continue;
            out = {x, fy}; return true;
        }
        return false;
    }

    std::vector<u32> stamp_; u32 stamp_id_ = 0;
    // Flood-fill outwards from a seed, sideways and downwards only (the way a liquid settles).
    void pool(int sx, int sy, MaterialId m, int maxc) {
        if (stamp_.empty()) stamp_.assign((size_t)W * H, 0);
        ++stamp_id_;
        std::deque<Vec2i> q; q.push_back({sx, sy}); stamp_[(size_t)sy * W + sx] = stamp_id_;
        std::vector<Vec2i> cells;
        while (!q.empty() && (int)cells.size() < maxc) {
            Vec2i c = q.front(); q.pop_front();
            if (!air(c.x, c.y)) continue;
            cells.push_back(c);
            static const int dx[3] = {-1, 1, 0}, dy[3] = {0, 0, 1};
            for (int i = 0; i < 3; ++i) {
                int nx = c.x + dx[i], ny = c.y + dy[i];
                if (nx < 9 || nx >= W - 9 || ny >= H - 9) continue;
                u32& st = stamp_[(size_t)ny * W + nx];
                if (st == stamp_id_) continue;
                st = stamp_id_; q.push_back({nx, ny});
            }
        }
        for (Vec2i c : cells) set(c.x, c.y, m);
    }

    void pools() {
        for (int b = 0; b < 5; ++b) {
            int y0 = b * H / 5, y1 = (b + 1) * H / 5;
            int count = 16;
            for (int i = 0; i < count; ++i) {
                Vec2i p; if (!floor_spot(p, y0, y1)) continue;
                float r = rng.unit(); MaterialId m = water;
                switch (b) {
                    case 0: m = r < 0.6f ? water : (r < 0.88f ? oil : sludge); break;
                    case 1: m = r < 0.45f ? water : (r < 0.62f ? cryo : (r < 0.8f ? oil : water)); break;
                    case 2: m = r < 0.4f ? slime : (r < 0.7f ? sludge : water); break;
                    case 3: m = r < 0.55f ? lava : (r < 0.75f ? oil : (r < 0.88f ? sludge : water)); break;
                    case 4: m = r < 0.4f ? acid : (r < 0.7f ? lava : (r < 0.85f ? water : sludge)); break;
                }
                pool(p.x, p.y, m, rng.range(250, 1700));
            }
            // powder piles: sand, gunpowder, gold, snow, soil
            for (int i = 0; i < 12; ++i) {
                Vec2i p; if (!floor_spot(p, y0, y1)) continue;
                float r = rng.unit(); MaterialId m = sand;
                if (b == 1) m = r < 0.7f ? snow : sand; else if (b == 2) m = r < 0.6f ? soil : gold;
                else if (b == 3) m = r < 0.4f ? gunpowder : gold; else if (b == 4) m = r < 0.5f ? gold : gunpowder;
                else m = r < 0.4f ? sand : (r < 0.7f ? soil : (r < 0.85f ? gunpowder : gold));
                pool(p.x, p.y - 4, m, rng.range(60, 260));
            }
            // methane pockets
            if (b <= 2) for (int i = 0; i < 4; ++i) {
                Vec2i p; if (!floor_spot(p, y0, y1)) continue;
                for (int yy = -8; yy < -1; ++yy) for (int xx = -5; xx <= 5; ++xx) if (air(p.x + xx, p.y + yy)) set(p.x + xx, p.y + yy, methane);
            }
        }
    }

    void decorate() {
        // lanterns, fungus clumps and crystals stuck to cave walls
        auto stick = [&](MaterialId m, int count, int w, int h, int y0, int y1) {
            for (int i = 0, ok = 0; i < count * 30 && ok < count; ++i) {
                int x = rng.range(12, W - 12), y = rng.range(y0, y1);
                if (!air(x, y) || !solid_at(x - 1, y) || !air(x + 1, y)) continue;
                for (int yy = 0; yy < h; ++yy) for (int xx = 0; xx < w; ++xx) if (solid_at(x - 1 - xx, y + yy) || air(x - 1 - xx, y + yy)) set(x - xx, y + yy, m);
                ++ok;
            }
        };
        for (int b = 0; b < 5; ++b) {
            int y0 = b * H / 5, y1 = (b + 1) * H / 5;
            stick(lantern, b == 0 ? 36 : 14, 2, 3, y0, y1);
            if (b == 2) { stick(fungus, 120, 3, 2, y0, y1); }
            if (b == 1 || b == 4) { stick(crystal, 70, 2, 3, y0, y1); }
            if (b == 3) stick(brick, 60, 2, 6, y0, y1);
            if (b == 0) {  // mine scaffolding: wooden planks bridging gaps
                for (int i = 0; i < 30; ++i) {
                    Vec2i p; if (!floor_spot(p, y0, y1)) continue;
                    int len = rng.range(10, 22), yy = p.y - rng.range(8, 14);
                    bool free = true; for (int x = 0; x < len; ++x) free &= air(p.x + x, yy) && air(p.x + x, yy - 1);
                    if (!free) continue;
                    for (int x = 0; x < len; ++x) { set(p.x + x, yy, wood); set(p.x + x, yy + 1, wood); }
                    for (int d = 0; d < 20 && air(p.x + 1, yy + 2 + d); ++d) set(p.x + 1, yy + 2 + d, wood);
                }
            }
        }
    }

    void start_room() {
        int cx = (int)g.spawn.x, fy = (int)g.spawn.y;
        // carve room
        for (int y = fy - 34; y <= fy; ++y) for (int x = cx - 46; x <= cx + 46; ++x) {
            float dxn = (x - cx) / 46.f;
            if (y >= fy - 34 + (int)(8 * dxn * dxn * dxn * dxn)) set(x, y, MATERIAL_NONE);
        }
        for (int y = fy + 1; y <= fy + 4; ++y) for (int x = cx - 48; x <= cx + 48; ++x) set(x, y, brick);
        for (int y = fy - 34; y <= fy + 4; ++y) { for (int t = 0; t < 3; ++t) { set(cx - 49 - t, y, brickwork); set(cx + 49 + t, y, brickwork); } }
        for (int x = cx - 52; x <= cx + 52; ++x) for (int t = 0; t < 3; ++t) set(x, fy - 36 - t, brickwork);
        // lanterns and a small puddle
        for (int k = -2; k <= 2; ++k) { int x = cx + k * 20; for (int a = 0; a < 3; ++a) { set(x, fy - 26 + a, lantern); set(x + 1, fy - 26 + a, lantern); } for (int yy = 1; yy < 8; ++yy) set(x, fy - 26 - yy, wood); }
        for (int y = fy - 3; y <= fy; ++y) for (int x = cx - 38; x <= cx - 26; ++x) set(x, y, water);
        // an exit shaft down on the right-hand side
        for (int y = fy + 1; y <= fy + 4; ++y) for (int x = cx + 30; x <= cx + 38; ++x) set(x, y, MATERIAL_NONE);
        carve_disc(cx + 34, fy + 20, 7);
        for (int y = fy + 4; y < fy + 60; ++y) carve_disc(cx + 34 + (int)(10 * std::sin(y * 0.07f)), y, 6);
        // wooden hut with oil and gunpowder barrels to experiment on
        for (int x = cx + 12; x <= cx + 24; ++x) { set(x, fy - 12, wood); set(x, fy - 11, wood); }
        for (int y = fy - 11; y <= fy; ++y) { set(cx + 12, y, wood); set(cx + 24, y, wood); }
        for (int y = fy - 4; y <= fy; ++y) for (int x = cx + 14; x <= cx + 22; ++x) set(x, y, oil);
        for (int y = fy - 6; y <= fy - 3; ++y) for (int x = cx - 14; x <= cx - 8; ++x) set(x, y, gunpowder);
    }

    void populate() {
        static const EKind K[5][4] = {
            {EKind::Blob, EKind::Blob, EKind::Bat, EKind::Mage},
            {EKind::Blob, EKind::Bat, EKind::Zombie, EKind::Zombie},
            {EKind::Zombie, EKind::Blob, EKind::Zombie, EKind::Bat},
            {EKind::Blob, EKind::Bat, EKind::Zombie, EKind::Mage},
            {EKind::Zombie, EKind::Blob, EKind::Mage, EKind::Bat}};
        for (int b = 0; b < 5; ++b) {
            int y0 = std::max(b * H / 5, 160), y1 = (b + 1) * H / 5;
            for (int i = 0; i < 16; ++i) {
                Vec2i p; if (!floor_spot(p, y0, y1)) continue;
                EKind k = K[b][rng.below(4)];
                g.spawn_enemy(k, Vec2f{(f32)p.x + 0.5f, (f32)p.y - (k == EKind::Bat ? 22.f : 0.f)});
            }
        }
    }
};

void Game::build_world() {
    register_extra_materials(sim->materials());
    spawn = Vec2f{(f32)cfg.world_w / 2, 100};
    WorldBuilder w(*this);
    w.terrain(); w.shafts(); w.pools(); w.decorate(); w.start_room();
    // settle liquids and powders before the player arrives (only awake chunks cost anything)
    sim->grid().wake_all();
    for (int i = 0; i < 90; ++i) sim->advance();
    bodies = std::make_unique<PixelBodySystem>(*sim);
    MaterialId wood = sim->materials().find_by_name("wood"), metal = sim->materials().find_by_name("metal");
    int cx = (int)spawn.x, fy = (int)spawn.y;
    bodies->spawn_rect(cx - 30, fy - 12, 10, 10, wood);
    bodies->spawn_rect(cx - 18, fy - 14, 12, 12, wood);
    bodies->spawn_rect(cx - 17, fy - 28, 8, 8, wood);
    bodies->spawn_disc(cx + 32, fy - 8, 6, wood);
    bodies->spawn_rect(cx + 38, fy - 8, 14, 6, metal);
    w.populate();
    say("WELCOME - LMB CAST  WASD MOVE  TAB CUSTOMIZE");
}

} // namespace vampphysics::play
