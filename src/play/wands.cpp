#include "vampphysics/play/play.h"
#include <algorithm>
#include <cmath>

namespace vampphysics::play {

static const SpellDef SPELLS[SP_COUNT] = {
    {"EMPTY",        '.', {60, 60, 70},    false, 0,  0,    0,   0,  0,    0},
    {"SPARK BOLT",   'S', {255, 205, 90},  false, 5,  0.05f, 380, 5,  1.2f, 0},
    {"FIREBOLT",     'F', {255, 120, 40},  false, 12, 0.10f, 300, 9,  1.5f, 45},
    {"DIGGING BOLT", 'D', {205, 205, 120}, false, 9,  0.05f, 520, 0,  0.55f, 0},
    {"BOMB",         'B', {255, 70, 70},   false, 25, 0.35f, 170, 0,  4.0f, 430},
    {"WATER",        'W', {80, 150, 255},  false, 5,  0.02f, 260, 0,  0,    0},
    {"OIL",          'O', {120, 84, 40},   false, 5,  0.02f, 260, 0,  0,    0},
    {"ACID",         'A', {150, 255, 70},  false, 8,  0.02f, 260, 0,  0,    0},
    {"FROST BOLT",   'C', {130, 215, 255}, false, 10, 0.08f, 330, 6,  1.3f, 20},
    {"LIGHTNING",    'L', {200, 215, 255}, false, 15, 0.10f, 0,   14, 0,    0},
    {"DOUBLE CAST",  '2', {255, 255, 255}, true,  0,  0.10f, 0,   0,  0,    0},
    {"SPEED UP",     '>', {120, 255, 160}, true,  3, -0.03f, 0,   0,  0,    0},
    {"DAMAGE PLUS",  '+', {255, 110, 110}, true,  5,  0.0f,  0,   0,  0,    0},
    {"TRIGGER",      'T', {255, 215, 90},  true,  3,  0.0f,  0,   0,  0,    0},
    {"LAVA",         'v', {255, 90, 20},   false, 14, 0.04f, 250, 0,  0,    0},
    {"SLIME",        'm', {130, 215, 100}, false, 6,  0.02f, 260, 0,  0,    0},
    {"BLOOD",        'b', {170, 20, 30},   false, 4,  0.02f, 260, 0,  0,    0},
    {"POISON",       'p', {160, 220, 70},  false, 8,  0.02f, 260, 0,  0,    0},
    {"WHISKEY",      'w', {210, 225, 255}, false, 5,  0.02f, 260, 0,  0,    0},
    {"SAND",         's', {214, 186, 126}, false, 4,  0.02f, 240, 0,  0,    0},
    {"GUNPOWDER",    'g', {120, 108, 100}, false, 6,  0.02f, 240, 0,  0,    0},
    {"SNOW",         'n', {236, 242, 252}, false, 4,  0.02f, 240, 0,  0,    0},
    {"CEMENT",       'c', {160, 160, 156}, false, 8,  0.04f, 230, 0,  0,    0},
    {"MIDAS",        'M', {255, 220, 100}, false, 40, 0.10f, 230, 0,  0,    0},
    {"TELEPORTATIUM",'t', {90, 140, 255},  false, 20, 0.06f, 240, 0,  0,    0},
    {"HEALTHIUM",    'h', {250, 130, 210}, false, 25, 0.06f, 240, 0,  0,    0},
    {"PURIFY POWDER",'u', {210, 236, 255}, false, 12, 0.04f, 240, 0,  0,    0},
    {"VOID",         'V', {60, 20, 90},    false, 35, 0.10f, 230, 0,  0,    0},
    {"SWAMP GAS",    'y', {160, 210, 120}, false, 6,  0.02f, 200, 0,  0,    0},
    {"STEAM BURST",  'e', {230, 232, 240}, false, 6,  0.02f, 200, 0,  0,    0},
    {"GOLD NUGGETS", 'G', {245, 205, 70},  false, 10, 0.04f, 240, 0,  0,    0},
    {"DYNAMITE",     'd', {230, 80, 60},   false, 30, 0.40f, 190, 0,  1.8f, 430},
    {"NUKE",         'N', {255, 255, 120}, false, 120, 0.90f, 140, 0, 4.0f, 430},
    {"TRIPLE CAST",  '3', {255, 255, 255}, true,  0,  0.14f, 0,   0,  0,    0},
    {"HEAVY SHOT",   'H', {255, 160, 90},  true,  8,  0.05f, 0,   0,  0,    0},
};
static const char* emitter_material(SpellId s) {
    switch (s) {
        case SP_WATER: return "water"; case SP_OIL: return "oil"; case SP_ACID: return "acid"; case SP_LAVA: return "lava";
        case SP_SLIME: return "slime"; case SP_BLOOD: return "blood"; case SP_POISON: return "poison"; case SP_ALCOHOL: return "alcohol";
        case SP_SAND: return "sand"; case SP_GUNPOWDER: return "gunpowder"; case SP_SNOW: return "snow"; case SP_CEMENT: return "cement";
        case SP_MIDAS: return "midas"; case SP_TELEPORT: return "teleportatium"; case SP_HEALTH: return "healthium";
        case SP_PURIFY: return "purifying_powder"; case SP_VOID: return "void_liquid"; case SP_METHANE: return "methane";
        case SP_STEAM: return "steam"; case SP_GOLD: return "gold"; default: return nullptr;
    }
}
const SpellDef& spell_def(SpellId id) { return SPELLS[id < SP_COUNT ? id : SP_NONE]; }

// ---------------------------------------------------------------- effects ----
void Game::add_light(Vec2f p, float r, float g, float b, float radius, float life) {
    Light l; l.pos = p; l.r = r; l.g = g; l.b = b; l.radius = radius; l.life = life; l.max_life = life > 0 ? life : 1;
    lights.push_back(l);
}

void Game::spark_burst(Vec2f p, int n, float speed, float r, float g, float b, float life, float gravity) {
    for (int i = 0; i < n && fx.size() < 6000; ++i) {
        float a = rng_.unit() * 6.2831853f, s = speed * (0.25f + rng_.unit());
        FxParticle f; f.pos = p; f.vel = {std::cos(a) * s, std::sin(a) * s};
        float k = 0.7f + rng_.unit() * 0.5f;
        f.r = r * k; f.g = g * k; f.b = b * k; f.life = f.max_life = life * (0.5f + rng_.unit());
        f.gravity = gravity; f.drag = 1.5f; f.bounce = true;
        fx.push_back(f);
    }
}

void Game::explode_at(Vec2f p, int radius, float power, float damage, float fire, bool from_player) {
    ExplosionDesc d; d.center = Vec2i{(i32)p.x, (i32)p.y}; d.radius = radius; d.power = power; d.fire = fire; d.debris = 0.45f;
    sim->explode(d);
    mark_dirty((int)p.x, (int)p.y, radius);
    float dist = (p - player->pos).length();
    shake = std::min(14.f, shake + radius * 0.22f * std::max(0.15f, 1.f - dist / 260.f));
    if (radius >= 14 && dist < 200) flash = std::min(0.6f, flash + 0.25f);
    float k = std::min(1.f, radius / 24.f);
    add_light(p, 255, 190, 110, radius * 4.5f + 30, 0.45f);
    add_light(p, 255, 120, 40, radius * 7.f, 0.9f);
    rings.push_back(Ring{p, 2.f, radius * 5.5f, 0.35f, 0.35f, 255, 210, 150});
    spark_burst(p, 14 + radius * 2, 120 + radius * 7.f, 255, 190, 90, 0.8f, 260);
    spark_burst(p, 6 + radius / 2, 60 + radius * 3.f, 255, 255, 230, 0.35f, 0);
    // embers that linger and flicker
    for (int i = 0; i < radius && fx.size() < 6000; ++i) {
        FxParticle f; f.pos = p + Vec2f{(rng_.unit() - .5f) * radius, (rng_.unit() - .5f) * radius};
        f.vel = {(rng_.unit() - .5f) * 40.f, -20.f - rng_.unit() * 60.f}; f.r = 255; f.g = 140 + rng_.unit() * 60; f.b = 40;
        f.life = f.max_life = 1.2f + rng_.unit(); f.gravity = -15; f.drag = 0.8f; fx.push_back(f);
    }
    (void)k;
    if (damage > 0) {
        for (auto& e : enemies) {
            if (e.dead) continue;
            Vec2f c = e.body->pos + Vec2f{0, -6};
            float dd = (c - p).length();
            if (dd < radius * 1.4f) {
                float fall = 1.f - dd / (radius * 1.4f);
                Vec2f dir = (c - p).normalized();
                hurt_enemy(e, damage * (0.3f + 0.7f * fall), dir * (140.f * fall + 40.f) + Vec2f{0, -60.f}, fire > 0.3f);
            }
        }
        float dd = (player->pos + Vec2f{0, -6} - p).length();
        if (dd < radius * 1.3f) {
            float fall = 1.f - dd / (radius * 1.3f);
            damage_player(damage * 0.5f * (0.3f + 0.7f * fall));
            Vec2f dir = (player->pos + Vec2f{0, -6} - p).normalized();
            player->vel = player->vel + dir * (170.f * fall) + Vec2f{0, -40.f * fall};
        }
    }
    (void)from_player;
}

// -------------------------------------------------------------------- shots ----
static Vec2f rot(Vec2f v, float a) { float c = std::cos(a), s = std::sin(a); return {v.x * c - v.y * s, v.x * s + v.y * c}; }

void Game::fire_shot(const Shot& s, Vec2f pos, Vec2f dir, bool from_player) {
    const SpellDef& d = spell_def(s.spell);
    MaterialSystem& M = sim->materials();
    Color col = d.color;
    if (const char* em = emitter_material(s.spell)) {
        MaterialId m = M.find_by_name(em);
        float sp = d.speed * s.speed_mul;
        sim->emit(pos.x, pos.y, dir.x * sp, dir.y * sp, m, 30, 0.30f);
        spark_burst(pos, 4, 40, col.r, col.g, col.b, 0.25f, 100);
        add_light(pos, col.r, col.g, col.b, 40, 0.1f);
        return;
    }
    if (s.spell == SP_LIGHTNING) {
        Vec2f p = pos; Vec2f v = dir; int n = 0;
        add_light(pos, 190, 210, 255, 90, 0.18f);
        for (; n < 70; ++n) {
            v = rot(v, (rng_.unit() - 0.5f) * 0.55f); v = (v * 0.7f + dir * 0.3f).normalized();
            p = p + v * 2.f;
            int x = (int)std::floor(p.x), y = (int)std::floor(p.y);
            const Cell& c = sim->grid().cell(x, y);
            bool hit = false;
            if (c.material != MATERIAL_NONE) { const auto& mp = M[c.material]; hit = mp.type == CellType::Solid || (c.flags & FLAG_BODY); }
            if (!sim->grid().in_bounds(x, y)) hit = true;
            for (int k = 0; k < 2; ++k) {
                FxParticle f; f.pos = p + Vec2f{(rng_.unit() - .5f), (rng_.unit() - .5f)}; f.vel = {0, 0};
                f.r = 170; f.g = 200; f.b = 255; f.life = f.max_life = 0.10f + rng_.unit() * 0.12f; f.size = 1;
                if (fx.size() < 6000) fx.push_back(f);
            }
            if (n % 6 == 0) add_light(p, 150, 180, 255, 36, 0.1f);
            if (from_player) for (auto& e : enemies) if (!e.dead && (e.body->pos + Vec2f{0, -6} - p).length() < 6.f) { hurt_enemy(e, (d.damage + s.dmg_add), v * 90.f, false); hit = true; }
            if (hit) {
                if (sim->grid().in_bounds(x, y)) sim->ignite(x, y);
                spark_burst(p, 14, 120, 190, 215, 255, 0.4f, 200);
                add_light(p, 190, 215, 255, 70, 0.25f);
                break;
            }
            if (c.material != MATERIAL_NONE && M[c.material].type == CellType::Gas && M[c.material].burnable) sim->ignite(x, y);
        }
        shake = std::min(14.f, shake + 1.5f);
        return;
    }
    Projectile p; p.pos = pos; p.shot = s; p.from_player = from_player;
    p.vel = dir * (d.speed * s.speed_mul); p.life = d.life; p.damage = d.damage + s.dmg_add;
    p.gravity = d.gravity; p.r = col.r; p.g = col.g; p.b = col.b;
    if (is_bomb_spell(s.spell)) p.fuse = s.spell == SP_NUKE ? 3.0f : s.spell == SP_DYNAMITE ? 1.6f : 2.0f;
    projectiles.push_back(std::move(p));
}

struct Mods { float speed = 1.f, dmg = 0.f; };

static void draw_spell(Wand& w, int& idx, Mods m, std::vector<Shot>& out, float& mana, float& delay, int guard) {
    if (guard > 12) return;
    int n = (int)w.order.size();
    while (idx < n) {
        SpellId sp = w.slots[w.order[idx++]];
        if (sp == SP_NONE) continue;
        const SpellDef& d = spell_def(sp);
        mana += d.mana; delay += d.delay;
        switch (sp) {
            case SP_DOUBLE: draw_spell(w, idx, m, out, mana, delay, guard + 1); draw_spell(w, idx, m, out, mana, delay, guard + 1); return;
            case SP_SPEED:  m.speed *= 1.8f; continue;
            case SP_DAMAGE: m.dmg += 10.f; continue;
            case SP_HEAVY:  m.dmg += 25.f; m.speed *= 0.65f; continue;
            case SP_TRIPLE: for (int k = 0; k < 3; ++k) draw_spell(w, idx, m, out, mana, delay, guard + 1); return;
            case SP_TRIGGER: {
                size_t before = out.size();
                draw_spell(w, idx, m, out, mana, delay, guard + 1);       // the carrier
                if (out.size() > before) {
                    std::vector<Shot> payload;
                    draw_spell(w, idx, Mods{}, payload, mana, delay, guard + 1);   // what is cast on impact
                    out[before].payload = std::move(payload);
                }
                return; }
            default: { Shot s; s.spell = sp; s.speed_mul = m.speed; s.dmg_add = m.dmg; out.push_back(std::move(s)); return; }
        }
    }
}

static void reorder(Wand& w, Rng& rng) {
    w.order.resize(w.slots.size());
    for (size_t i = 0; i < w.order.size(); ++i) w.order[i] = (int)i;
    if (w.shuffle) for (int i = (int)w.order.size() - 1; i > 0; --i) std::swap(w.order[i], w.order[rng.below(i + 1)]);
}

bool Game::cast_wand(Wand& w, Vec2f origin, Vec2f dir) {
    if (w.delay_t > 0 || w.recharge_t > 0) return false;
    if (w.order.size() != w.slots.size()) { reorder(w, rng_); w.next = 0; }
    bool any = false; for (SpellId s : w.slots) if (s != SP_NONE) any = true;
    if (!any) return false;
    int idx = w.next; std::vector<Shot> shots; float mana = 0, delay = 0;
    int start = idx;
    draw_spell(w, idx, Mods{}, shots, mana, delay, 0);
    if (shots.empty() && idx >= (int)w.order.size()) { w.next = 0; w.recharge_t = w.recharge; reorder(w, rng_); return false; }
    if (mana > w.mana) { w.delay_t = 0.15f; (void)start; return false; }   // not enough mana: nothing is spent
    w.mana -= mana;
    w.next = idx;
    w.delay_t = std::max(0.02f, w.cast_delay + delay);
    if (w.next >= (int)w.order.size()) {        // deck exhausted: reload
        w.next = 0; w.recharge_t = w.recharge; reorder(w, rng_);
    }
    float base = std::atan2(dir.y, dir.x);
    for (const Shot& s : shots) {
        float a = base + (rng_.unit() - .5f) * 2.f * w.spread * 0.0174533f;
        fire_shot(s, origin, Vec2f{std::cos(a), std::sin(a)}, true);
    }
    const Color c = spell_def(shots.empty() ? SP_SPARK : shots[0].spell).color;
    add_light(origin, c.r, c.g, c.b, 55, 0.08f);
    spark_burst(origin, 4, 60, c.r, c.g, c.b, 0.25f, 0);
    shake = std::min(14.f, shake + 0.35f);
    return true;
}

// -------------------------------------------------------------- projectiles ----
void Game::update_projectiles() {
    MaterialSystem& M = sim->materials();
    const Grid& g = sim->grid();
    // work on a local list: payload shots and spawns push into `projectiles` meanwhile
    std::vector<Projectile> cur; cur.swap(projectiles);
    for (auto& p : cur) {
        if (!p.alive) continue;
        const SpellDef& d = spell_def(p.shot.spell);
        p.life -= TICK_DT;
        if (p.fuse >= 0) p.fuse -= TICK_DT;
        bool detonate = false, hit_something = false;
        Vec2f dirv = p.vel.length() > 1 ? p.vel.normalized() : Vec2f{0, -1};
        if (!p.stuck) {
            p.vel.y += p.gravity * TICK_DT;
            int steps = std::max(1, (int)std::ceil(p.vel.length() * TICK_DT));
            Vec2f stepv = p.vel * (TICK_DT / steps);
            for (int s = 0; s < steps && !hit_something; ++s) {
                Vec2f np = p.pos + stepv;
                int x = (int)std::floor(np.x), y = (int)std::floor(np.y);
                if (!g.in_bounds(x, y)) { hit_something = true; break; }
                const Cell& c = g.cell(x, y);
                bool block = false;
                if (c.material != MATERIAL_NONE) {
                    const MaterialProps& mp = M[c.material];
                    block = mp.type == CellType::Solid || mp.type == CellType::Powder || (c.flags & FLAG_BODY) ||
                            (mp.type == CellType::Liquid && p.shot.spell != SP_DIG);
                    if (p.shot.spell == SP_DIG && mp.type != CellType::Gas && mp.type != CellType::Fire) {
                        if (mp.durability <= 5) {
                            // carve a round tunnel; leaves a little dust
                            mark_dirty(x, y, 4);
                            for (int oy = -3; oy <= 3; ++oy) for (int ox = -3; ox <= 3; ++ox) {
                                if (ox * ox + oy * oy > 10) continue;
                                int cx = x + ox, cy = y + oy;
                                if (!g.in_bounds(cx, cy)) continue;
                                const Cell& cc = g.cell(cx, cy);
                                if (cc.material == MATERIAL_NONE || (cc.flags & FLAG_BODY)) continue;
                                const MaterialProps& cm = M[cc.material];
                                if (cm.type == CellType::Solid && cm.durability <= 5) { sim->set_pixel(cx, cy, MATERIAL_NONE); if (rng_.chance(0.04f)) spark_burst(Vec2f{(f32)cx, (f32)cy}, 1, 40, 190, 170, 130, 0.4f, 120); }
                            }
                            block = false;
                        } else block = true;
                    }
                }
                if (block) {
                    if (is_bomb_spell(p.shot.spell)) {   // bombs thud and roll to rest
                        p.stuck = true; p.vel = {0, 0};
                        // sit on top of the surface
                        for (int up = 0; up < 6; ++up) { const Cell& cu = g.cell((int)p.pos.x, (int)p.pos.y); if (cu.material == MATERIAL_NONE) break; p.pos.y -= 1; }
                        spark_burst(p.pos, 3, 30, 200, 200, 200, 0.2f, 100);
                        break;
                    }
                    hit_something = true; break;
                }
                p.pos = np;
                // enemies / player
                if (p.from_player) {
                    for (auto& e : enemies) if (!e.dead && std::fabs(e.body->pos.x - p.pos.x) < 6 && p.pos.y > e.body->pos.y - 15 && p.pos.y < e.body->pos.y + 1) {
                        if (is_bomb_spell(p.shot.spell) || p.shot.spell == SP_DIG) continue;
                        hurt_enemy(e, p.damage, dirv * 120.f, p.shot.spell == SP_FIREBOLT);
                        hit_something = true; break;
                    }
                } else {
                    if (std::fabs(player->pos.x - p.pos.x) < 5 && p.pos.y > player->pos.y - 15 && p.pos.y < player->pos.y + 1) {
                        damage_player(p.damage); hit_something = true;
                    }
                }
            }
            // trail and light while flying
            if (!p.stuck) {
                if (p.shot.spell == SP_FIREBOLT) {
                    sim->emit(p.pos.x, p.pos.y, -p.vel.x * 0.1f, -p.vel.y * 0.1f, M.find_by_name("fire"), 1, 0.4f, true);
                    add_light(p.pos, 255, 130, 50, 48);
                } else add_light(p.pos, p.r, p.g, p.b, p.shot.spell == SP_DIG ? 34 : 42);
                if (fx.size() < 6000 && p.shot.spell != SP_DIG) {
                    FxParticle f; f.pos = p.pos; f.vel = {(rng_.unit() - .5f) * 25.f, (rng_.unit() - .5f) * 25.f};
                    f.r = p.r; f.g = p.g; f.b = p.b; f.life = f.max_life = 0.25f + rng_.unit() * 0.2f; f.drag = 3; fx.push_back(f);
                }
            }
        } else {
            add_light(p.pos, 255, 90, 60, 30 + 16 * (p.fuse > 0 && std::fmod(p.fuse, 0.4f) < 0.2f));
        }
        if (is_bomb_spell(p.shot.spell) && p.fuse <= 0) detonate = true;   // fuse started at 2 s and only counts down
        if (p.life <= 0 && !is_bomb_spell(p.shot.spell)) hit_something = p.shot.spell == SP_DIG ? false : true;
        if (p.life <= 0 && p.shot.spell == SP_DIG) { p.alive = false; }
        if (hit_something || detonate) {
            switch (p.shot.spell) {
                case SP_SPARK: explode_at(p.pos, 4, 1.5f, 0, 0.12f, p.from_player); sim->ignite((int)p.pos.x, (int)p.pos.y); break;
                case SP_FIREBOLT:
                    explode_at(p.pos, 9, 3.5f, 0, 0.7f, p.from_player);
                    sim->emit(p.pos.x, p.pos.y, -dirv.x * 30, -dirv.y * 30, M.find_by_name("fire"), 10, 0.9f, true);
                    break;
                case SP_FROST: {
                    MaterialId cryo = M.find_by_name("cryo");
                    sim->emit(p.pos.x, p.pos.y, -dirv.x * 25, -dirv.y * 25 - 20, cryo, 20, 0.7f);
                    spark_burst(p.pos, 20, 110, 150, 215, 255, 0.7f, 120);
                    add_light(p.pos, 130, 210, 255, 70, 0.4f);
                    break; }
                case SP_BOMB: explode_at(p.pos, 28, 9.f, 95, 0.5f, p.from_player); break;
                case SP_DYNAMITE: explode_at(p.pos, 18, 6.5f, 70, 0.6f, p.from_player); break;
                case SP_NUKE:
                    explode_at(p.pos, 62, 13.5f, 320, 0.9f, p.from_player);   // power stays under durability 14 so bedrock + temple brick survive
                    flash = 0.9f; shake = 14.f; spark_burst(p.pos, 120, 380, 255, 230, 150, 1.4f, 120);
                    for (int k = 0; k < 3; ++k) rings.push_back(Ring{p.pos, 2.f + k * 6.f, 520.f - k * 90.f, 0.8f + k * 0.15f, 0.8f + k * 0.15f, 255, 230, 170});
                    break;
                case SP_DIG: spark_burst(p.pos, 6, 60, 205, 205, 120, 0.4f, 160); break;
                default: break;
            }
            for (const Shot& pl : p.shot.payload) {      // trigger payload: cast where the carrier ended
                float a = (rng_.unit() - .5f) * 0.6f;
                Vec2f dd = rot(dirv.length() > 0 ? dirv : Vec2f{0, -1}, a);
                fire_shot(pl, p.pos - dirv * 2.f, dd, p.from_player);
            }
            p.alive = false;
        }
        (void)d;
    }
    for (auto& p : cur) if (p.alive) projectiles.push_back(std::move(p));
}

} // namespace vampphysics::play
