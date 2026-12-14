#include <map>
#include "vampphysics/play/play.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

namespace vampphysics::play {

const char* const BUILD_MATS[] = {"sand", "water", "oil", "acid", "lava", "gunpowder", "snow", "wood", "slime", "cryo", "methane", "gold", "ice", "rock", "fire"};

Game::Game(const GameConfig& c) : cfg(c) {
    sim = std::make_unique<Simulation>(cfg.world_w, cfg.world_h);
    sim->set_seed(cfg.seed);
    int th = cfg.threads > 0 ? cfg.threads : std::max(1, (int)std::thread::hardware_concurrency() - 1);
    sim->set_threads(th);
    rng_.reseed(cfg.seed ^ 0xBEEF);
    look = PlayerLook{};
    build_world();
    sim->materials().finalize();
    player = std::make_unique<Character>(*sim, spawn);
    make_wands();
    for (int i = 0; i < BUILD_COUNT; ++i) { MaterialId m = sim->materials().find_by_name(BUILD_MATS[i]); if (m != MATERIAL_NONE) inv[m] = 16 * 40; }   // 40 blocks of everything to start
    cam = spawn - Vec2f{VIEW_W / 2.f, VIEW_H / 2.f + 20.f};
}

void Game::make_wands() {
    auto mk = [&](const char* name, bool shuffle, int cap, float mana, float charge, float delay, float rech, float spread, std::vector<SpellId> s) {
        Wand w; w.name = name; w.shuffle = shuffle; w.capacity = cap; w.mana_max = w.mana = mana; w.mana_charge = charge;
        w.cast_delay = delay; w.recharge = rech; w.spread = spread; s.resize(cap, SP_NONE); w.slots = s; return w;
    };
    wands.clear();
    wands.push_back(mk("SPARK WAND",  false, 4, 150, 70, 0.12f, 0.30f, 3.f, {SP_SPARK, SP_DOUBLE, SP_SPARK, SP_SPARK}));
    wands.push_back(mk("BOMB CASTER", false, 3, 240, 45, 0.30f, 0.80f, 1.f, {SP_TRIGGER, SP_FIREBOLT, SP_BOMB}));
    wands.push_back(mk("MINER",       false, 4, 200, 60, 0.10f, 0.40f, 1.f, {SP_DIG, SP_SPEED, SP_DIG, SP_LIGHTNING}));
    wands.push_back(mk("ALCHEMIST",   true,  5, 260, 80, 0.10f, 0.60f, 5.f, {SP_WATER, SP_OIL, SP_ACID, SP_FROST, SP_FIREBOLT}));
    // scroll wheel cycles through all of these
    wands.push_back(mk("INFERNO",     false, 5, 300, 70, 0.14f, 0.50f, 2.f, {SP_LAVA, SP_TRIPLE, SP_FIREBOLT, SP_FIREBOLT, SP_DAMAGE}));
    wands.push_back(mk("PLAGUE",      true,  6, 280, 90, 0.08f, 0.50f, 6.f, {SP_POISON, SP_SLIME, SP_BLOOD, SP_METHANE, SP_FIREBOLT, SP_ACID}));
    wands.push_back(mk("MIDAS TOUCH", false, 5, 400, 120, 0.10f, 0.60f, 3.f, {SP_SAND, SP_MIDAS, SP_GOLD, SP_PURIFY, SP_WATER}));
    wands.push_back(mk("DEMOLITION",  false, 4, 600, 90, 0.40f, 0.90f, 1.f, {SP_DYNAMITE, SP_DYNAMITE, SP_TRIGGER, SP_NUKE}));
    wands.push_back(mk("STORMCALLER", false, 5, 320, 80, 0.12f, 0.45f, 2.f, {SP_TRIPLE, SP_LIGHTNING, SP_LIGHTNING, SP_LIGHTNING, SP_DAMAGE}));
    wands.push_back(mk("LABORATORY",  true,  6, 500, 150, 0.06f, 0.40f, 5.f, {SP_TELEPORT, SP_HEALTH, SP_ALCOHOL, SP_STEAM, SP_SNOW, SP_CEMENT}));
    cur_wand = 0;
}

Vec2f Game::hand_pos() const { return player->pos + Vec2f{(f32)pose.facing * 1.f, -8.f}; }

void Game::spawn_enemy(EKind k, Vec2f feet) {
    Enemy e; e.kind = k;
    CharacterConfig cc; cc.jump_enabled = false;
    switch (k) {
        case EKind::Blob:   cc.width = 8;  cc.height = 7;  cc.walk_speed = 38; cc.max_health = 26; cc.levitation_max = 0.4f; cc.levitation_recharge = 2; break;
        case EKind::Bat:    cc.width = 6;  cc.height = 5;  cc.walk_speed = 70; cc.max_health = 14; cc.levitation_max = 999; cc.levitation_accel = 900; cc.gravity = 400; cc.levitation_max_speed = 70; break;
        case EKind::Mage:   cc.width = 6;  cc.height = 14; cc.walk_speed = 42; cc.max_health = 42; break;
        case EKind::Zombie: cc.width = 6;  cc.height = 14; cc.walk_speed = 30; cc.max_health = 70; break;
    }
    cc.burn_dps = 12;
    e.body = std::make_unique<Character>(*sim, feet, cc);
    e.body->health = cc.max_health; e.hp = e.max_hp = cc.max_health;
    e.wander = rng_.unit() * 6.28f; e.cd = rng_.unit() * 2.f;
    if (k == EKind::Mage) { e.look = PlayerLook{}; e.look.randomize(rng_); e.look.hat = 0; e.look.robe = 0; e.look.hat_col = 0; e.look.beard = 2; e.look.magic = 7; }
    if (k == EKind::Zombie) { e.look.skin = 5; e.look.robe = 7; e.look.hat = 5; e.look.hair = 8; e.look.beard = 0; e.look.robe_style = 1; e.look.trim = 11; }
    e.gold = (k == EKind::Bat ? 2 : k == EKind::Blob ? 4 : 8);
    enemies.push_back(std::move(e));
}

void Game::hurt_enemy(Enemy& e, float dmg, Vec2f knock, bool burn) {
    if (e.dead) return;
    e.body->health -= dmg; e.hurt = 0.25f;
    e.body->vel = e.body->vel + knock * 0.6f;
    if (burn) { e.body->burning = true; e.body->burn_time = 3.f; }
    Vec2f c = e.body->pos + Vec2f{0, -5};
    spark_burst(c, 5, 70, 255, 90, 90, 0.35f, 220);
    MaterialId blood = sim->materials().find_by_name(e.kind == EKind::Blob ? "slime" : "blood");
    sim->emit(c.x, c.y, knock.x * 0.3f, knock.y * 0.3f - 20, blood, 3, 0.8f);
}

void Game::damage_player(float dmg) {
    if (player->dead || dmg <= 0) return;
    player->health -= dmg; hurt_flash = 1.f; shake = std::min(14.f, shake + dmg * 0.25f);
    Vec2f c = player->pos + Vec2f{0, -6};
    spark_burst(c, 6, 80, 255, 60, 60, 0.4f, 200);
    sim->emit(c.x, c.y, 0, -30, sim->materials().find_by_name("blood"), 3, 0.8f);
}

void Game::respawn() {
    player = std::make_unique<Character>(*sim, spawn);
    for (auto& w : wands) { w.mana = w.mana_max; w.delay_t = w.recharge_t = 0; w.next = 0; }
    projectiles.clear(); say("YOU RISE AGAIN");
}

void Game::update_enemies() {
    const Vec2f pp = player->pos;
    for (auto& e : enemies) {
        if (e.dead) continue;
        Character& b = *e.body;
        float dx = pp.x - b.pos.x, dy = pp.y - b.pos.y; float dist = std::sqrt(dx * dx + dy * dy);
        e.awake = dist < 280;
        if (!e.awake) continue;
        e.anim += TICK_DT; e.hurt = std::max(0.f, e.hurt - TICK_DT); e.cd -= TICK_DT;
        CharacterInput in;
        e.facing = dx >= 0 ? 1 : -1;
        const float sgn = dx >= 0 ? 1.f : -1.f;
        switch (e.kind) {
            case EKind::Blob:
            case EKind::Zombie:
                if (dist < 200 && !player->dead) in.move_x = sgn * 0.8f; else in.move_x = std::sin(e.anim * 0.6f + e.wander) > 0.2f ? 0.4f : -0.4f;
                if (b.grounded && e.cd <= 0 && dist < 170) { e.cd = 1.2f + rng_.unit(); b.vel.y = -130; b.grounded = false; }   // lumbering hop
                break;
            case EKind::Bat:
                b.levitation = b.config().levitation_max;
                in.levitate = b.pos.y > pp.y - 30 + 14 * std::sin(e.anim * 4.f);
                in.move_x = dist < 220 ? sgn * (0.5f + 0.5f * std::sin(e.anim * 3.f)) : std::sin(e.anim + e.wander) * 0.5f;
                break;
            case EKind::Mage: {
                float want = dist < 80 ? -1.f : (dist > 150 ? 1.f : 0.f);
                in.move_x = sgn * want * 0.8f;
                if (e.cd <= 0 && dist < 210 && !player->dead) {
                    e.cd = 1.5f + rng_.unit();
                    Vec2f from = b.pos + Vec2f{(f32)e.facing * 3.f, -9.f};
                    Vec2f aim = (pp + Vec2f{0, -7} - from).normalized();
                    Shot s; s.spell = SP_SPARK; s.speed_mul = 0.55f; s.dmg_add = 3.f;
                    fire_shot(s, from, aim, false);
                    add_light(from, 255, 70, 60, 50, 0.12f);
                }
                if (b.grounded && rng_.chance(0.004f)) b.vel.y = -120;
                break; }
        }
        b.update(in);
        // contact damage
        float cdmg = e.kind == EKind::Zombie ? 12.f : (e.kind == EKind::Mage ? 0.f : 7.f);
        if (cdmg > 0 && !player->dead && std::fabs(dx) < (b.config().width + 6) * 0.5f + 1 && std::fabs(dy) < 12 + b.config().height * 0.3f && e.cd < 0.9f) {
            if (frame % 40 == 0) { damage_player(cdmg); player->vel = player->vel + Vec2f{sgn * 90.f, -60.f}; }
        }
        // burning enemies glow and shed fire
        if (b.burning) {
            add_light(b.pos + Vec2f{0, -6}, 255, 130, 40, 44);
            if (rng_.chance(0.5f)) {
                FxParticle f; f.pos = b.pos + Vec2f{(rng_.unit() - .5f) * 5, -4 - rng_.unit() * 8}; f.vel = {(rng_.unit() - .5f) * 10, -30 - rng_.unit() * 30};
                f.r = 255; f.g = 120 + rng_.unit() * 90; f.b = 30; f.life = f.max_life = 0.4f + rng_.unit() * 0.3f; f.gravity = -40; fx.push_back(f);
            }
        }
        if (e.kind == EKind::Mage || e.kind == EKind::Blob) { /* glow like the real thing */
            Color mc = e.kind == EKind::Mage ? PlayerLook::magic_c(e.look.magic) : Color{110, 230, 90};
            add_light(b.pos + Vec2f{0, -5}, mc.r * 0.6f, mc.g * 0.6f, mc.b * 0.6f, e.kind == EKind::Mage ? 34 : 26);
        }
        if (b.health <= 0 || b.dead) {
            e.dead = true;
            Vec2f c = b.pos + Vec2f{0, -5};
            spark_burst(c, 22, 130, 255, 200, 120, 0.6f, 240);
            add_light(c, 255, 170, 90, 70, 0.3f);
            MaterialId blood = sim->materials().find_by_name(e.kind == EKind::Blob ? "slime" : "blood");
            sim->emit(c.x, c.y, 0, -30, blood, 22, 1.2f);
            sim->emit(c.x, c.y, 0, -50, sim->materials().find_by_name("gold"), e.gold, 1.0f);
        }
    }
    enemies.erase(std::remove_if(enemies.begin(), enemies.end(), [](const Enemy& e) { return e.dead; }), enemies.end());
}


// Ambient life: a few random pixels in view per frame get a chance to throw off an effect that
// suits their material. Cheap (sampled, not scanned) and purely cosmetic.
// ======================= Minecraft-style survival blocks =======================
bool Game::in_reach(int bx, int by) const {
    Vec2f c{(float)bx + BLOCK * 0.5f, (float)by + BLOCK * 0.5f};
    return (c - (player->pos + Vec2f{0, -8})).length() <= REACH;
}

int Game::mine_block(int bx, int by) {
    Grid& g = sim->grid(); const MaterialSystem& M = sim->materials(); int got = 0;
    for (int y = by; y < by + BLOCK; ++y) for (int x = bx; x < bx + BLOCK; ++x) {
        if (!g.in_bounds(x, y)) continue;
        const Cell& c = g.cell(x, y);
        if (c.material == MATERIAL_NONE || (c.flags & FLAG_BODY)) continue;
        const MaterialProps& mp = M[c.material];
        if (mp.durability >= 14) continue;                          // bedrock and temple brick cannot be mined
        if (mp.type != CellType::Solid && mp.type != CellType::Powder) continue;
        inv[c.material]++; ++got;
        if (fx_rng_.chance(0.35f)) {                                // chips fly off
            FxParticle f; f.pos = {x + 0.5f, y + 0.5f}; f.vel = {(fx_rng_.unit() - .5f) * 70.f, -20.f - fx_rng_.unit() * 50.f};
            f.r = mp.color.r; f.g = mp.color.g; f.b = mp.color.b; f.life = f.max_life = 0.5f; f.gravity = 260; f.additive = false; fx.push_back(f);
        }
        sim->set_pixel(x, y, MATERIAL_NONE);
    }
    if (got > 0) mark_dirty(bx + BLOCK / 2, by + BLOCK / 2, 4);
    return got;
}

int Game::place_block(int bx, int by, MaterialId m) {
    if (m == MATERIAL_NONE) return 0;
    Grid& g = sim->grid();
    int need = 0;
    for (int y = by; y < by + BLOCK; ++y) for (int x = bx; x < bx + BLOCK; ++x) {
        if (!g.in_bounds(x, y)) return 0;
        const Cell& c = g.cell(x, y);
        if (c.flags & FLAG_BODY) return 0;
        if (c.material == MATERIAL_NONE) ++need;
    }
    if (need == 0 || inv[m] < need) return 0;
    // never entomb the player
    const float px = player->pos.x, py = player->pos.y;
    if (bx + BLOCK > px - 4 && bx < px + 4 && by + BLOCK > py - 17 && by < py + 1) return 0;
    for (int y = by; y < by + BLOCK; ++y) for (int x = bx; x < bx + BLOCK; ++x)
        if (g.cell(x, y).material == MATERIAL_NONE) sim->set_pixel(x, y, m);
    inv[m] -= need;
    return need;
}

// ======================= Teardown-style structural integrity =======================
void Game::mark_dirty(int cx, int cy, int r) {
    dirty_.push_back({cx - r - 48, cy - r - 48, cx + r + 48, cy + r + 48, cx - r - 6, cy - r - 6, cx + r + 6, cy + r + 6});
    if (dirty_.size() > 10) dirty_.erase(dirty_.begin());
}

// Flood-fills the static solids in a window. A group is "supported" if it reaches the bottom/edge of the
// world, an unbreakable material (durability >= 14), or is simply huge (the main terrain). Anything else is
// floating: it is cut out of the terrain and becomes a rigid pixel body that falls and tumbles.
// If a medium-sized group touches the window edge we cannot tell yet whether it is supported, so the window
// grows (up to 3 times) until the whole structure is inside it.
int Game::collapse_scan(int x0, int y0, int x1, int y1, int ix0, int iy0, int ix1, int iy1) {
    const bool use_inner = ix1 >= ix0 && iy1 >= iy0;
    Grid& g = sim->grid(); const MaterialSystem& M = sim->materials();
    const int GW = g.width(), GH = g.height();
    x0 = std::max(0, x0); y0 = std::max(0, y0); x1 = std::min(GW - 1, x1); y1 = std::min(GH - 1, y1);
    auto structural = [&](int x, int y) {
        const Cell& c = g.cell(x, y);
        return c.material != MATERIAL_NONE && !(c.flags & FLAG_BODY) && M[c.material].type == CellType::Solid;
    };
    const int MIN_CELLS = 6, MAX_CELLS = 9000;   // (a loose mass above 600 px shatters into chunks below)
    std::vector<std::vector<int>> loose;
    for (int pass = 0; pass < 3; ++pass) {
        const int w = x1 - x0 + 1, h = y1 - y0 + 1; if (w <= 2 || h <= 2) return 0;
        std::vector<u8> seen((size_t)w * h, 0); std::vector<int> stack; loose.clear(); bool need_grow = false;
        for (int sy = y0; sy <= y1; ++sy) for (int sx = x0; sx <= x1; ++sx) {
            if (seen[(size_t)(sy - y0) * w + (sx - x0)] || !structural(sx, sy)) continue;
            std::vector<int> comp; bool anchored = false, edge = false, touched = !use_inner;
            stack.clear(); stack.push_back(sy * GW + sx); seen[(size_t)(sy - y0) * w + (sx - x0)] = 1;
            while (!stack.empty()) {
                int id = stack.back(); stack.pop_back(); comp.push_back(id);
                int x = id % GW, y = id / GW;
                if (use_inner && x >= ix0 && x <= ix1 && y >= iy0 && y <= iy1) touched = true;
                if (x == 0 || y == 0 || x == GW - 1 || y == GH - 1 || M[g.cell(x, y).material].durability >= 14) anchored = true;
                static const int DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; ++k) {
                    int nx = x + DX[k], ny = y + DY[k];
                    if (nx < 0 || ny < 0 || nx >= GW || ny >= GH) continue;
                    if (nx < x0 || nx > x1 || ny < y0 || ny > y1) { if (structural(nx, ny)) edge = true; continue; }   // continues outside the window
                    size_t si = (size_t)(ny - y0) * w + (nx - x0);
                    if (seen[si] || !structural(nx, ny)) continue;
                    seen[si] = 1; stack.push_back(ny * GW + nx);
                }
                if (comp.size() > (size_t)MAX_CELLS) anchored = true;
            }
            if (anchored || !touched) continue;           // supported, or not something this damage affected
            if (edge) { need_grow = true; continue; }
            loose.push_back(std::move(comp));
        }
        if (need_grow && pass < 2 && (long)w * h < 90000) { x0 = std::max(0, x0 - 64); y0 = std::max(0, y0 - 64); x1 = std::min(GW - 1, x1 + 64); y1 = std::min(GH - 1, y1 + 64); continue; }
        break;
    }
    int made = 0;
    const int PIECE_MAX = 600, TILE = 20, MAX_PER_SCAN = 16, MAX_BODIES = 60;
    for (const auto& comp : loose) {
        // big masses shatter into tile-sized chunks (the body system is happiest with small bodies)
        std::vector<std::vector<int>> pieces;
        if ((int)comp.size() <= PIECE_MAX) pieces.push_back(comp);
        else {
            std::map<long, std::vector<int>> tiles;
            for (int id : comp) tiles[(long)((id % GW) / TILE) * 100000L + (id / GW) / TILE].push_back(id);
            for (auto& kv : tiles) pieces.push_back(std::move(kv.second));
        }
        int dust_cells = 0, bx_lo = 1 << 30, by_lo = 1 << 30, bx_hi = -1, by_hi = -1;
        for (const auto& pc : pieces) {
            int bx0 = 1 << 30, by0 = 1 << 30, bx1 = -1, by1 = -1;
            for (int id : pc) { int x = id % GW, y = id / GW; bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); by0 = std::min(by0, y); by1 = std::max(by1, y); }
            const int bw = bx1 - bx0 + 1, bh = by1 - by0 + 1;
            std::vector<MaterialId> pix((size_t)bw * bh, MATERIAL_NONE);
            for (int id : pc) { int x = id % GW, y = id / GW; pix[(size_t)(y - by0) * bw + (x - bx0)] = g.cell(x, y).material; }
            for (int id : pc) sim->set_pixel(id % GW, id / GW, MATERIAL_NONE);
            const bool tiny = (int)pc.size() < MIN_CELLS || made >= MAX_PER_SCAN || (int)bodies->body_count() >= MAX_BODIES;
            if (!tiny) { bodies->spawn(Vec2f{(float)bx0, (float)by0}, bw, bh, pix); ++made; ++collapsed_total; }
            dust_cells += (int)pc.size();
            bx_lo = std::min(bx_lo, bx0); by_lo = std::min(by_lo, by0); bx_hi = std::max(bx_hi, bx1); by_hi = std::max(by_hi, by1);
        }
        const int dn = std::min(48, dust_cells / 8 + 3);                  // dust cloud + rumble
        for (int i = 0; i < dn && fx.size() < 6000; ++i) {
            FxParticle f; f.pos = {bx_lo + fx_rng_.unit() * (bx_hi - bx_lo + 1), by_lo + fx_rng_.unit() * (by_hi - by_lo + 1)};
            f.vel = {(fx_rng_.unit() - .5f) * 40.f, -6.f - fx_rng_.unit() * 24.f}; f.r = 150; f.g = 142; f.b = 132;
            f.life = f.max_life = 0.8f + fx_rng_.unit() * 1.2f; f.gravity = -6; f.drag = 1.2f; f.additive = false; fx.push_back(f);
        }
        shake = std::min(10.f, shake + std::min(4.f, comp.size() / 120.f));
    }
    return made;
}

void Game::ambient_fx() {
    if (fx.size() > 1800) return;
    const Grid& g = sim->grid(); const MaterialSystem& M = sim->materials();
    auto emit = [&](float x, float y, float vx, float vy, float r, float gg, float b, float life, float grav, float drag = 0.f) {
        FxParticle p; p.pos = {x, y}; p.vel = {vx, vy}; p.r = r; p.g = gg; p.b = b; p.life = p.max_life = life; p.gravity = grav; p.drag = drag; fx.push_back(p);
    };
    for (int i = 0; i < 90; ++i) {
        int x = (int)cam.x + (int)fx_rng_.below(VIEW_W), y = (int)cam.y + (int)fx_rng_.below(VIEW_H);
        if (!g.in_bounds(x, y)) continue;
        MaterialId id = g.cell(x, y).material; if (id == MATERIAL_NONE) continue;
        const MaterialProps& mp = M[id];
        const bool open_above = y > 0 && g.cell(x, y - 1).material == MATERIAL_NONE;
        if ((mp.type == CellType::Fire || mp.on_fire) && fx_rng_.chance(open_above ? 0.12f : 0.02f))
            emit(x + 0.5f, y, (fx_rng_.unit() - 0.5f) * 14.f, -22.f - fx_rng_.unit() * 26.f, 255, 150, 50, 0.5f + fx_rng_.unit() * 0.6f, -6.f, 0.4f);   // embers
        else if (open_above && mp.texture == TEX_BUBBLE && fx_rng_.chance(0.08f))
            emit(x + 0.5f, y - 1, (fx_rng_.unit() - 0.5f) * 6.f, -10.f, mp.color.r * 0.8f, mp.color.g * 0.8f, mp.color.b * 0.8f, 0.7f, -2.f, 0.5f);   // fumes
        else if (mp.texture == TEX_SPARKLE && fx_rng_.chance(0.02f))
            emit(x + 0.5f, y + 0.5f, 0, 0, 255, 245, 190, 0.25f, 0);                                  // glitter
        else if (mp.texture == TEX_CRYSTAL && mp.glow > 0 && fx_rng_.chance(0.04f))
            emit(x + 0.5f, y + 0.5f, (fx_rng_.unit() - 0.5f) * 5.f, -6.f, mp.color.r, mp.color.g, mp.color.b, 0.6f, 0, 0.5f);   // motes
        else if (mp.body_effect != FX_NONE && open_above && fx_rng_.chance(0.1f))
            emit(x + 0.5f, y - 1, (fx_rng_.unit() - 0.5f) * 8.f, -14.f, mp.color.r, mp.color.g, mp.color.b, 0.8f, -4.f, 0.5f);   // magic sparkle
        else if (mp.type == CellType::Liquid && mp.on_fire && open_above && fx_rng_.chance(0.02f))
            emit(x + 0.5f, y - 1, (fx_rng_.unit() - 0.5f) * 20.f, -40.f, 255, 200, 90, 0.4f, 120.f);          // lava spit
    }
    // ---- biome weather: each biome has its own drifting particles ---------------------------------
    {
        const int bm = biome_at((int)(cam.y + VIEW_H / 2));
        for (int i = 0; i < 4; ++i) {
            float x = cam.x + fx_rng_.unit() * VIEW_W, y = cam.y + fx_rng_.unit() * VIEW_H;
            if (!g.in_bounds((int)x, (int)y) || g.cell((int)x, (int)y).material != MATERIAL_NONE) continue;
            FxParticle f; f.pos = {x, y};
            switch (bm) {
                case 0: if (!fx_rng_.chance(0.10f)) continue;                                           // coal pits: slow grey dust motes
                    f.vel = {(fx_rng_.unit() - .5f) * 6.f, (fx_rng_.unit() - .3f) * 4.f}; f.r = 150; f.g = 140; f.b = 130; f.life = f.max_life = 3.f; break;
                case 1: if (!fx_rng_.chance(0.35f)) continue;                                           // snowy depths: falling snow
                    f.pos.y = cam.y + fx_rng_.unit() * 10.f; f.vel = {(fx_rng_.unit() - .3f) * 14.f, 16.f + fx_rng_.unit() * 10.f};
                    f.r = 235; f.g = 242; f.b = 255; f.life = f.max_life = 6.f; f.additive = false; break;
                case 2: if (!fx_rng_.chance(0.18f)) continue;                                           // fungal caverns: glowing spores
                    f.vel = {(fx_rng_.unit() - .5f) * 8.f, -3.f - fx_rng_.unit() * 5.f}; f.r = 90; f.g = 255; f.b = 220; f.life = f.max_life = 4.f; break;
                case 3: if (!fx_rng_.chance(0.25f)) continue;                                           // hiisi base: drifting ash and sparks
                    f.vel = {(fx_rng_.unit() - .3f) * 10.f, 6.f + fx_rng_.unit() * 8.f}; f.r = 190; f.g = 110; f.b = 70; f.life = f.max_life = 4.f; f.additive = fx_rng_.chance(0.3f); break;
                default: if (!fx_rng_.chance(0.15f)) continue;                                          // vault: violet wisps
                    f.vel = {(fx_rng_.unit() - .5f) * 10.f, -5.f - fx_rng_.unit() * 6.f}; f.r = 180; f.g = 130; f.b = 255; f.life = f.max_life = 3.f; break;
            }
            fx.push_back(f);
        }
    }
    // ---- splash when the player enters / leaves a liquid, dust kicked up from powders ----------------
    if (!player->dead) {
        if (player->in_liquid != was_in_liquid_) {
            const Cell& cl = g.cell((int)player->pos.x, (int)player->pos.y - 2);
            const Cell& cw = cl.material != MATERIAL_NONE ? cl : g.cell((int)player->pos.x, (int)player->pos.y + 2);
            if (cw.material != MATERIAL_NONE && M[cw.material].type == CellType::Liquid) {
                Color lc = M[cw.material].color; float v = std::min(1.5f, std::fabs(player->vel.y) / 120.f + 0.4f);
                for (int i = 0; i < 18; ++i) emit(player->pos.x + (fx_rng_.unit() - .5f) * 6.f, player->pos.y - 3, (fx_rng_.unit() - .5f) * 70.f, -(40.f + fx_rng_.unit() * 90.f) * v,
                                                  lc.r, lc.g, lc.b, 0.7f, 260.f);
            }
            was_in_liquid_ = player->in_liquid;
        }
        if (player->grounded && std::fabs(player->vel.x) > 35.f && fx_rng_.chance(0.30f)) {
            const Cell& gc = g.cell((int)player->pos.x, (int)player->pos.y + 1);
            if (gc.material != MATERIAL_NONE && M[gc.material].type == CellType::Powder) {
                Color dc = M[gc.material].color;
                emit(player->pos.x, player->pos.y, -player->vel.x * 0.15f + (fx_rng_.unit() - .5f) * 10.f, -8.f - fx_rng_.unit() * 14.f,
                     std::min(255.f, dc.r * 1.2f), std::min(255.f, dc.g * 1.2f), std::min(255.f, dc.b * 1.2f), 0.45f, 60.f, 1.f);
            }
        }
    }
    // dripping stains off the player
    if (!player->dead) {
        struct D { float t; float r, g, b; };
        D ds[] = {{player->wet, 90, 150, 235}, {player->oiled, 60, 44, 28}, {player->bloody, 170, 20, 30}, {player->slimy, 120, 205, 100}, {player->poisoned, 140, 225, 70}};
        for (const D& d : ds) if (d.t > 0 && fx_rng_.chance(0.10f)) {
            float px = player->pos.x + (fx_rng_.unit() - 0.5f) * 5.f, py = player->pos.y - 2.f - fx_rng_.unit() * 10.f;
            emit(px, py, (fx_rng_.unit() - 0.5f) * 6.f, 4.f, d.r, d.g, d.b, 0.6f, 160.f);
        }
    }
}

void Game::update_fx() {
    const Grid& g = sim->grid();
    for (auto& p : fx) {
        p.life -= TICK_DT; p.vel.y += p.gravity * TICK_DT;
        float d = std::max(0.f, 1.f - p.drag * TICK_DT); p.vel = p.vel * d;
        Vec2f np = p.pos + p.vel * TICK_DT;
        if (p.bounce) {
            int x = (int)std::floor(np.x), y = (int)std::floor(np.y);
            if (g.in_bounds(x, y)) {
                MaterialId m = g.cell(x, y).material;
                if (m != MATERIAL_NONE && sim->materials()[m].type == CellType::Solid) {
                    if (!(g.cell((int)std::floor(p.pos.x), y).material != MATERIAL_NONE && sim->materials()[g.cell((int)std::floor(p.pos.x), y).material].type == CellType::Solid)) p.vel.y = -p.vel.y * 0.4f;
                    else p.vel.x = -p.vel.x * 0.4f;
                    np = p.pos;
                }
            }
        }
        p.pos = np;
    }
    fx.erase(std::remove_if(fx.begin(), fx.end(), [](const FxParticle& p) { return p.life <= 0; }), fx.end());
    for (auto& l : lights) if (l.life > 0) l.life -= TICK_DT;
    lights.erase(std::remove_if(lights.begin(), lights.end(), [](const Light& l) { return l.life >= 0 && l.life <= 0; }), lights.end());
    for (auto& r : rings) { r.radius += r.speed * TICK_DT; r.life -= TICK_DT; }
    rings.erase(std::remove_if(rings.begin(), rings.end(), [](const Ring& r) { return r.life <= 0; }), rings.end());
}

void Game::collect_gold() {
    const Grid& g = sim->grid(); MaterialId gm = sim->materials().find_by_name("gold"); int got = 0;
    for (int y = (int)player->pos.y - 15; y <= (int)player->pos.y + 1; ++y)
        for (int x = (int)player->pos.x - 5; x <= (int)player->pos.x + 5; ++x)
            if (g.in_bounds(x, y) && g.cell(x, y).material == gm && !(g.cell(x, y).flags & FLAG_BODY)) { sim->set_pixel(x, y, MATERIAL_NONE); ++got; }
    if (got) {
        gold += got;
        for (int i = 0; i < std::min(got, 3); ++i) spark_burst(player->pos + Vec2f{0, -8}, 2, 40, 255, 220, 90, 0.4f, -60);
    }
}

void Game::update(const Input& in) {
    auto pressed = [&](Key k) { return in.held[k] && !prev_.held[k]; };
    lights.erase(std::remove_if(lights.begin(), lights.end(), [](const Light& l) { return l.life < 0; }), lights.end());
    ++frame;
    if (pressed(K_ESC)) { if (customizing) customizing = false; else quit = true; }
    if (pressed(K_DEBUG)) show_debug = !show_debug;
    if (pressed(K_SAVE)) say(save("noita_save.dat") ? "GAME SAVED" : "SAVE FAILED");
    if (pressed(K_LOAD)) say(load("noita_save.dat") ? "GAME LOADED" : "NO SAVE FOUND");
    if (pressed(K_CUSTOM)) customizing = !customizing;

    // ---- character customizer (world is paused while open) --------------------
    if (customizing) {
        constexpr int FIELDS = 10;
        if (pressed(K_DOWN)) custom_field = (custom_field + 1) % FIELDS;
        if (pressed(K_UP)) custom_field = (custom_field + FIELDS - 1) % FIELDS;
        int d = (pressed(K_RIGHT) ? 1 : 0) - (pressed(K_LEFT) ? 1 : 0) + in.wheel;
        if (d) {
            auto wrap = [&](int& v, int n) { v = ((v + d) % n + n) % n; };
            switch (custom_field) {
                case 0: wrap(look.hat, PlayerLook::HATS); break;   case 1: wrap(look.hat_col, 16); break;
                case 2: wrap(look.robe, 16); break;                case 3: wrap(look.robe_style, PlayerLook::ROBE_STYLES); break;
                case 4: wrap(look.trim, 16); break;                case 5: wrap(look.skin, 8); break;
                case 6: wrap(look.hair, 10); break;                case 7: wrap(look.beard, PlayerLook::BEARDS); break;
                case 8: wrap(look.boots, 16); break;               case 9: wrap(look.magic, 10); break;
            }
        }
        if (pressed(K_RANDOM) || pressed(K_ENTER)) look.randomize(rng_);
        pose.time += TICK_DT; pose.walk += 0.05f; pose.facing = 1; pose.aim_x = 1; pose.aim_y = 0;
        prev_ = in; return;
    }
    if (pressed(K_RANDOM)) look.randomize(rng_);

    if (pressed(K_BUILD)) {
        build_state = (build_state + 1) % 3; build_mode = build_state > 0;
        if (build_state == 2) { MaterialId cm = sim->materials().find_by_name(BUILD_MATS[build_mat]); if (cm != MATERIAL_NONE) creative_mat = (int)cm; }
        say(build_state == 1 ? "SURVIVAL BUILD - LMB MINE  RMB PLACE  WHEEL BLOCK" : build_state == 2 ? "CREATIVE BUILD - LMB PAINT  RMB ERASE  WHEEL: ALL MATERIALS" : "BUILD MODE OFF");
    }
    if (build_state == 2 && in.wheel) { int n = (int)sim->materials().count() - 1; creative_mat = ((creative_mat - 1 + in.wheel) % n + n) % n + 1; }
    else if (build_mode && in.wheel) build_mat = ((build_mat + in.wheel) % BUILD_COUNT + BUILD_COUNT) % BUILD_COUNT;
    if (!build_mode) {
        if (in.wheel) cur_wand = ((cur_wand + in.wheel) % (int)wands.size() + (int)wands.size()) % (int)wands.size();
        for (int i = 0; i < 4; ++i) if (pressed((Key)(K_1 + i))) cur_wand = i;
    }
    if (pressed(K_RESPAWN) && player->dead) respawn();

    auto t0 = std::chrono::steady_clock::now();
    // ---- player ----------------------------------------------------------------
    CharacterInput ci;
    if (!player->dead) {
        ci.move_x = (in.held[K_RIGHT] ? 1.f : 0.f) - (in.held[K_LEFT] ? 1.f : 0.f);
        ci.levitate = in.held[K_UP]; ci.down = in.held[K_DOWN];
    }
    player->update(ci);
    Vec2f mouse_w = cam + Vec2f{(f32)in.mx, (f32)in.my};
    Vec2f hand = hand_pos();
    Vec2f aim = (mouse_w - hand).normalized(); if (aim.length() < 0.1f) aim = {1, 0};
    if (!player->dead) pose.facing = mouse_w.x >= player->pos.x ? 1 : -1;
    pose.aim_x = aim.x; pose.aim_y = aim.y;
    pose.moving = player->grounded && std::fabs(player->vel.x) > 8.f;
    pose.walk += std::fabs(player->vel.x) * TICK_DT * 0.22f;
    pose.levitating = in.held[K_UP] && !player->grounded && player->levitation > 0 && !player->dead;
    pose.burning = player->burning; pose.hurt = std::max(0.f, hurt_flash - 0.4f) * 1.4f; pose.time += TICK_DT; pose.vy = player->vel.y;
    hurt_flash = std::max(0.f, hurt_flash - TICK_DT * 2.5f);

    for (auto& w : wands) {
        w.mana = std::min(w.mana_max, w.mana + w.mana_charge * TICK_DT);
        w.delay_t = std::max(0.f, w.delay_t - TICK_DT); w.recharge_t = std::max(0.f, w.recharge_t - TICK_DT);
    }
    // tip of the wand (computed by the sprite routine, used as the muzzle)
    Canvas dummy; dummy.resize(1, 1);
    Vec2f tip = draw_wizard(dummy, (int)player->pos.x, (int)player->pos.y, look, pose);
    if (!player->dead && !build_mode && in.held[K_FIRE]) { if (cast_wand(wands[cur_wand], tip, (mouse_w - tip).normalized())) { Color mc = spell_def(wands[cur_wand].slots.empty() ? SP_NONE : wands[cur_wand].slots[0]).color; spark_burst(tip, 3, 60, mc.r, mc.g, mc.b, 0.18f, 60); add_light(tip, mc.r, mc.g, mc.b, 34, 0.08f); } }
    if (build_state == 2 && !player->dead && (in.held[K_FIRE] || in.held[K_ALT])) {
        MaterialId m = in.held[K_ALT] ? MATERIAL_NONE : (MaterialId)creative_mat;
        int cx = (int)mouse_w.x, cy = (int)mouse_w.y, r = 3;
        for (int y = -r; y <= r; ++y) for (int x = -r; x <= r; ++x) if (x * x + y * y <= r * r && sim->grid().in_bounds(cx + x, cy + y)) {
            const Cell& c = sim->grid().cell(cx + x, cy + y);
            if (c.flags & FLAG_BODY) continue;
            if (m == MATERIAL_NONE || c.material == MATERIAL_NONE) sim->set_pixel(cx + x, cy + y, m);
        }
    }
    if (build_state == 1 && !player->dead) {                       // survival: snapped 4x4 blocks
        int bx = ((int)std::floor(mouse_w.x / BLOCK)) * BLOCK, by = ((int)std::floor(mouse_w.y / BLOCK)) * BLOCK;
        if (mine_cd_ > 0) --mine_cd_;
        if (mine_cd_ == 0 && (in.held[K_FIRE] || in.held[K_ALT]) && in_reach(bx, by)) {
            if (in.held[K_FIRE]) { if (mine_block(bx, by) > 0) mine_cd_ = 4; }
            else { MaterialId m = sim->materials().find_by_name(BUILD_MATS[build_mat]); if (place_block(bx, by, m) > 0) mine_cd_ = 3; }
        }
    }
    // player light + levitation exhaust
    Color mc = PlayerLook::magic_c(look.magic);
    if (!player->dead) {
        add_light(player->pos + Vec2f{0, -8}, 255, 232, 200, 96); add_light(player->pos + Vec2f{0, -8}, 255, 220, 180, 40);
        add_light(tip, mc.r, mc.g, mc.b, 30);
        if (pose.levitating && rng_.chance(0.8f)) {
            FxParticle f; f.pos = player->pos + Vec2f{(rng_.unit() - .5f) * 4, -1}; f.vel = {(rng_.unit() - .5f) * 25, 40 + rng_.unit() * 50};
            f.r = mc.r; f.g = mc.g; f.b = mc.b; f.life = f.max_life = 0.3f + rng_.unit() * 0.3f; f.drag = 2; fx.push_back(f);
        }
        if (player->burning && rng_.chance(0.7f)) {
            FxParticle f; f.pos = player->pos + Vec2f{(rng_.unit() - .5f) * 5, -3 - rng_.unit() * 9}; f.vel = {(rng_.unit() - .5f) * 12, -35 - rng_.unit() * 30};
            f.r = 255; f.g = 110 + rng_.unit() * 100; f.b = 30; f.life = f.max_life = 0.35f + rng_.unit() * 0.3f; f.gravity = -45; fx.push_back(f);
            add_light(player->pos + Vec2f{0, -6}, 255, 120, 40, 50);
        }
    }
    if (player->dead && toast_t <= 0) say("YOU DIED - PRESS R");
    collect_gold();

    update_projectiles();
    update_enemies();
    sim->advance();
    update_fx();
    ambient_fx();
    if (!dirty_.empty() && bodies && (frame & 3) == 0) { DirtyRect d = dirty_.back(); dirty_.pop_back(); collapse_scan(d.x0, d.y0, d.x1, d.y1, d.ix0, d.iy0, d.ix1, d.iy1); }
    auto t1 = std::chrono::steady_clock::now();
    ms_sim = ms_sim * 0.9f + 0.1f * std::chrono::duration<float, std::milli>(t1 - t0).count();

    // ---- camera -----------------------------------------------------------------
    Vec2f target = player->pos + Vec2f{0, -10} - Vec2f{VIEW_W / 2.f, VIEW_H / 2.f};
    target.x += (mouse_w.x - player->pos.x) * 0.12f; target.y += (mouse_w.y - player->pos.y) * 0.12f;
    cam = cam + (target - cam) * 0.12f;
    cam.x = std::clamp(cam.x, 0.f, (f32)(cfg.world_w - VIEW_W)); cam.y = std::clamp(cam.y, 0.f, (f32)(cfg.world_h - VIEW_H));
    shake = std::max(0.f, shake - 22.f * TICK_DT); flash = std::max(0.f, flash - TICK_DT * 1.5f);
    toast_t = std::max(0.f, toast_t - TICK_DT);
    prev_ = in;
}

// ------------------------------------------------------------------- save/load ----
template <class T> static void wr(FILE* f, const T& v) { fwrite(&v, sizeof(T), 1, f); }
template <class T> static bool rd(FILE* f, T& v) { return fread(&v, sizeof(T), 1, f) == 1; }

bool Game::save(const std::string& path) {
    FILE* f = fopen(path.c_str(), "wb"); if (!f) return false;
    const char magic[8] = {'N', 'O', 'I', 'T', 'A', 'S', 'V', '2'}; fwrite(magic, 1, 8, f);
    wr(f, cfg.world_w); wr(f, cfg.world_h);
    // run-length encode the cell grid. Rigid-body pixels (fallen rubble) are saved as plain terrain so nothing vanishes.
    const auto& cells = sim->grid().current_buffer();
    auto key = [&](const Cell& c) { Cell k = c; if (k.material == MATERIAL_NONE) { k = Cell{}; } k.flags = (u8)(k.flags & ~FLAG_BODY); k.stamp = 0; k.variant = 0; return k; };   // colour texture is regenerated on load
    size_t i = 0, n = cells.size();
    while (i < n) {
        Cell k = key(cells[i]); u32 run = 1;
        while (i + run < n && run < 0xFFFFFF) {
            Cell o = key(cells[i + run]);
            if (o.material != k.material || o.hp != k.hp || o.flags != k.flags || o.variant != k.variant || o.vx != k.vx || o.vy != k.vy) break;
            ++run;
        }
        wr(f, run); wr(f, k.material); wr(f, k.hp); wr(f, k.flags); wr(f, k.variant); wr(f, k.vx); wr(f, k.vy);
        i += run;
    }
    wr(f, (u32)0);
    wr(f, player->pos); wr(f, player->health); wr(f, player->levitation); wr(f, gold); wr(f, look);
    u32 nw = (u32)wands.size(); wr(f, nw);
    for (auto& w : wands) { wr(f, w.mana); for (int s = 0; s < w.capacity; ++s) wr(f, (u8)w.slots[s]); }
    u32 ne = (u32)enemies.size(); wr(f, ne);
    for (auto& e : enemies) { wr(f, (u8)e.kind); wr(f, e.body->pos); wr(f, e.body->health); wr(f, e.look); }
    fclose(f); return true;
}

bool Game::load(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
    char magic[8]; if (fread(magic, 1, 8, f) != 8 || std::string(magic, 8) != "NOITASV2") { fclose(f); return false; }
    int w, h; rd(f, w); rd(f, h);
    if (w != cfg.world_w || h != cfg.world_h) { fclose(f); return false; }
    for (auto& bi : bodies->bodies()) bodies->remove(bi.id);
    auto& cells = sim->grid().current_buffer(); size_t i = 0;
    for (;;) {
        u32 run; if (!rd(f, run) || run == 0) break;
        Cell c; rd(f, c.material); rd(f, c.hp); rd(f, c.flags); rd(f, c.variant); rd(f, c.vx); rd(f, c.vy);
        for (u32 k = 0; k < run && i < cells.size(); ++k, ++i) { cells[i] = c; if (c.material != MATERIAL_NONE) cells[i].variant = (u8)((i * 2654435761u) >> 24); }
    }
    sim->grid().wake_all();
    Vec2f pos; float hp, lev; rd(f, pos); rd(f, hp); rd(f, lev); rd(f, gold); rd(f, look);
    player = std::make_unique<Character>(*sim, pos); player->health = hp; player->levitation = lev;
    u32 nw; rd(f, nw);
    for (u32 k = 0; k < nw && k < wands.size(); ++k) { rd(f, wands[k].mana); for (int s = 0; s < wands[k].capacity; ++s) { u8 sp; rd(f, sp); wands[k].slots[s] = (SpellId)sp; } }
    u32 ne; rd(f, ne); enemies.clear();
    for (u32 k = 0; k < ne; ++k) { u8 kind; Vec2f p; float eh; PlayerLook l; rd(f, kind); rd(f, p); rd(f, eh); rd(f, l); spawn_enemy((EKind)kind, p); enemies.back().body->health = eh; enemies.back().look = l; }
    projectiles.clear(); fx.clear(); lights.clear();
    fclose(f); return true;
}

} // namespace vampphysics::play
