#include "vampphysics/character.h"
#include <algorithm>
#include <cmath>

namespace vampphysics {

Character::Character(Simulation& sim, Vec2f feet, CharacterConfig cfg)
    : pos(feet), health(cfg.max_health), levitation(cfg.levitation_max), breath(cfg.breath_max), m_sim(sim), m_cfg(cfg) {}

// Solid for walking purposes: terrain, rigid bodies, piled powder and the world edge.
bool Character::solid_cell(i32 x, i32 y) const {
    const Grid& g = m_sim.grid();
    if (!g.in_bounds(x, y)) return true;
    const Cell& c = g.at(x, y);
    if (c.material == MATERIAL_NONE) return false;
    if (c.flags & FLAG_BODY) return true;
    const CellType t = m_sim.materials()[c.material].type;
    return t == CellType::Solid || t == CellType::Powder;
}

bool Character::blocked_at(f32 x, f32 y) const {
    const i32 x0 = (i32)std::floor(x - m_cfg.width * 0.5f + 1e-4f);
    const i32 x1 = (i32)std::ceil(x + m_cfg.width * 0.5f - 1e-4f) - 1;
    const i32 y0 = (i32)std::floor(y - m_cfg.height + 1e-4f);
    const i32 y1 = (i32)std::ceil(y - 1e-4f) - 1;
    for (i32 cy = y0; cy <= y1; ++cy)
        for (i32 cx = x0; cx <= x1; ++cx)
            if (solid_cell(cx, cy)) return true;
    return false;
}

void Character::move_x(f32 dx) {
    while (std::fabs(dx) > 1e-5f) {
        f32 step = std::clamp(dx, -1.0f, 1.0f);
        dx -= step;
        if (!blocked_at(pos.x + step, pos.y)) { pos.x += step; continue; }
        // walk up small ledges and slopes
        bool stepped = false;
        if (grounded) {
            for (i32 k = 1; k <= m_cfg.step_height && !stepped; ++k) {
                if (!blocked_at(pos.x + step, pos.y - (f32)k)) {
                    pos.x += step;
                    pos.y -= (f32)k;
                    stepped = true;
                }
            }
        }
        if (!stepped) { vel.x = 0; return; }
    }
}

void Character::move_y(f32 dy) {
    while (std::fabs(dy) > 1e-5f) {
        f32 step = std::clamp(dy, -1.0f, 1.0f);
        dy -= step;
        if (!blocked_at(pos.x, pos.y + step)) { pos.y += step; continue; }
        if (step > 0) {                       // landed: put the feet exactly on the surface
            pos.y = std::floor(pos.y + step);
            if (blocked_at(pos.x, pos.y)) pos.y -= 1.0f;
            vel.y = 0;
        } else {                              // bumped the head
            f32 top = std::floor(pos.y + step - m_cfg.height) + 1.0f;
            pos.y = top + m_cfg.height;
            vel.y = 0;
        }
        return;
    }
}

void Character::sense_environment(f32 dt) {
    const Grid& g = m_sim.grid();
    const MaterialSystem& ms = m_sim.materials();
    const i32 x0 = (i32)std::floor(pos.x - m_cfg.width * 0.5f) - 1;
    const i32 x1 = (i32)std::ceil(pos.x + m_cfg.width * 0.5f);
    const i32 y0 = (i32)std::floor(pos.y - m_cfg.height) - 1;
    const i32 y1 = (i32)std::ceil(pos.y);

    i32 liquid_rows = 0, rows = 0;
    bool touch_fire = false, in_lava = false, in_acid = false, in_extinguisher = false;
    bool stain_seen[8] = {}, effect_seen[8] = {}, poison_seen = false;
    const i32 cx = (i32)std::floor(pos.x);
    for (i32 y = y0; y <= y1; ++y) {
        for (i32 x = x0; x <= x1; ++x) {
            if (!g.in_bounds(x, y)) continue;
            const Cell& c = g.at(x, y);
            if (c.material == MATERIAL_NONE || (c.flags & FLAG_BODY)) continue;
            const MaterialProps& p = ms[c.material];
            const bool inside = x >= x0 + 1 && x <= x1 - 1 && y >= y0 + 1 && y <= y1 - 1;   // overlapping the box proper
            if (p.type == CellType::Fire) touch_fire = true;
            if ((c.flags & FLAG_ON_FIRE) && p.type != CellType::Solid) touch_fire = true;
            if (p.type != CellType::Solid) {                 // anything loose that touches the body stains it
                if (p.stain != STAIN_NONE) { stain_seen[p.stain] = true; if (p.has_tag(TAG_POISON)) poison_seen = true; }
                if (inside && p.body_effect != FX_NONE) effect_seen[p.body_effect] = true;
            }
            if (!inside) continue;
            if (p.type == CellType::Liquid) {
                if (p.on_fire) in_lava = true;
                if (p.has_tag(TAG_ACID)) in_acid = true;
                if (p.has_tag(TAG_EXTINGUISH)) in_extinguisher = true;
            }
        }
        // count liquid on the centre column to estimate how deep we are
        if (y > y0 && y < y1) {
            ++rows;
            if (g.in_bounds(cx, y)) {
                const Cell& c = g.at(cx, y);
                if (c.material != MATERIAL_NONE && !(c.flags & FLAG_BODY) && ms[c.material].type == CellType::Liquid) ++liquid_rows;
            }
        }
    }
    in_liquid = rows > 0 && liquid_rows * 2 >= rows;
    {   // head cell
        i32 hy = (i32)std::floor(pos.y - m_cfg.height + 1.0f);
        head_under_liquid = g.in_bounds(cx, hy) && g.at(cx, hy).material != MATERIAL_NONE &&
                            ms[g.at(cx, hy).material].type == CellType::Liquid && !(g.at(cx, hy).flags & FLAG_BODY);
    }

    // ---- stains: refreshed while touching, otherwise they wear off (600 frames) ----------
    const f32 D = m_cfg.stain_duration;
    auto tick = [&](f32& t, bool refresh) { t = refresh ? D : std::max(0.0f, t - dt); };
    tick(wet, stain_seen[STAIN_WET]);   tick(oiled, stain_seen[STAIN_OIL]);
    tick(bloody, stain_seen[STAIN_BLOOD]); tick(slimy, stain_seen[STAIN_SLIME]);
    tick(toxic, stain_seen[STAIN_TOXIC]);
    tick(poisoned, poison_seen);
    hasted = std::max(0.0f, hasted - dt);
    teleport_cd = std::max(0.0f, teleport_cd - dt);

    // ---- magical liquids ---------------------------------------------------------------
    f32 heal_rate = 0;
    if (effect_seen[FX_HEAL]) heal_rate = 14.0f;
    if (effect_seen[FX_SPEED]) hasted = m_cfg.haste_duration;
    if (effect_seen[FX_LEVITATE]) levitation = m_cfg.levitation_max;
    if (effect_seen[FX_TELEPORT] && teleport_cd <= 0) {
        // blink to a random open spot nearby, like swimming in teleportatium
        for (int tries = 0; tries < 40; ++tries) {
            f32 ang = m_sim.rng().unit() * 6.2831853f, d = 40.0f + m_sim.rng().unit() * 90.0f;
            Vec2f np{pos.x + std::cos(ang) * d, pos.y + std::sin(ang) * d};
            if (!g.in_bounds((i32)np.x, (i32)np.y)) continue;
            if (blocked_at(np.x, np.y)) continue;
            bool wet_spot = false;
            for (i32 yy = (i32)np.y - (i32)m_cfg.height; yy <= (i32)np.y && !wet_spot; ++yy)
                if (g.in_bounds((i32)np.x, yy) && g.at((i32)np.x, yy).material != MATERIAL_NONE) wet_spot = true;
            if (wet_spot) continue;
            pos = np; vel = {0, 0}; teleport_cd = 1.0f; break;
        }
    }

    // ---- burning status ---------------------------------------------------------------------
    if ((in_extinguisher && !in_lava) || (wet > 0 && !in_lava)) burning = false;
    if (in_lava || (touch_fire && !fire_protected())) {
        if (!burning) burn_time = m_cfg.burn_duration * (oiled > 0 ? m_cfg.oil_burn_scale : 1.0f);
        else burn_time = std::max(burn_time, m_cfg.burn_duration * (oiled > 0 ? m_cfg.oil_burn_scale : 1.0f));
        burning = true;
    }
    if (burning) {
        burn_time -= dt;
        if (burn_time <= 0) burning = false;
    }

    f32 dmg = 0;
    if (burning) dmg += m_cfg.burn_dps * dt;
    if (in_lava) dmg += m_cfg.lava_dps * dt;
    if (in_acid) dmg += m_cfg.acid_dps * dt;

    // breath
    if (head_under_liquid) {
        breath = std::max(0.0f, breath - dt);
        if (breath <= 0) dmg += m_cfg.drown_dps * dt;
    } else {
        breath = std::min(m_cfg.breath_max, breath + 3.0f * dt);
    }
    last_damage = dmg;
    health -= dmg;
    if (poisoned > 0 && health > 1.0f) {                 // poison never takes the last point of health
        f32 pd = m_cfg.max_health * m_cfg.poison_pct_per_s * dt;
        health = std::max(1.0f, health - pd);
        last_damage += pd;
    }
    if (heal_rate > 0 && health > 0) health = std::min(m_cfg.max_health, health + heal_rate * dt);
    if (health <= 0) { health = 0; dead = true; }

    // a burning body sets its surroundings alight, just like it does in the game
    if (burning && m_sim.rng().chance(0.35f)) {
        i32 fx = (i32)std::floor(pos.x) + m_sim.rng().range(-(i32)(m_cfg.width * 0.5f), (i32)(m_cfg.width * 0.5f));
        i32 fy = (i32)std::floor(pos.y - m_cfg.height) + m_sim.rng().range(0, (i32)m_cfg.height / 2);
        if (g.in_bounds(fx, fy) && g.at(fx, fy).material == MATERIAL_NONE)
            m_sim.set_pixel(fx, fy, ms.find_by_name("fire"));
    }
}

void Character::update(const CharacterInput& in, f32 dt) {
    if (dead) { vel = {0, 0}; return; }
    sense_environment(dt);

    f32 speed_scale = in_liquid ? m_cfg.swim_speed_scale : 1.0f;
    if (slimy > 0) speed_scale *= m_cfg.slime_speed_scale;
    if (hasted > 0) speed_scale *= m_cfg.haste_speed_scale;
    // --- horizontal ---------------------------------------------------------
    const f32 target = in.move_x * m_cfg.walk_speed * speed_scale;
    const f32 accel = grounded ? m_cfg.ground_accel : m_cfg.air_accel;
    if (std::fabs(in.move_x) > 0.01f) {
        if (vel.x < target) vel.x = std::min(target, vel.x + accel * dt);
        else if (vel.x > target) vel.x = std::max(target, vel.x - accel * dt);
    } else {
        const f32 fr = (grounded ? m_cfg.ground_friction * (oiled > 0 ? m_cfg.oil_friction_scale : 1.0f) : m_cfg.air_accel * 0.25f) * dt;
        vel.x = std::fabs(vel.x) <= fr ? 0.0f : vel.x - std::copysign(fr, vel.x);
    }

    // --- vertical -----------------------------------------------------------
    f32 g = m_cfg.gravity * (in_liquid ? m_cfg.swim_gravity_scale : 1.0f);
    vel.y += g * dt;
    if (in_liquid) {
        vel.x *= std::max(0.0f, 1.0f - m_cfg.swim_drag * dt);
        vel.y *= std::max(0.0f, 1.0f - m_cfg.swim_drag * dt);
        if (in.levitate || in.jump) vel.y = std::max(vel.y - 900.0f * dt, -m_cfg.swim_up_speed);
        if (in.down) vel.y = std::min(vel.y + 600.0f * dt, m_cfg.swim_up_speed);
    } else {
        if (in.levitate && levitation > 0.0f) {
            vel.y = std::max(vel.y - m_cfg.levitation_accel * dt, -m_cfg.levitation_max_speed);
            levitation = std::max(0.0f, levitation - dt);
        }
        if (in.jump && m_cfg.jump_enabled && grounded) vel.y = -m_cfg.jump_speed;
    }
    vel.y = std::min(vel.y, m_cfg.max_fall_speed);
    if (grounded && !in.levitate) levitation = std::min(m_cfg.levitation_max, levitation + m_cfg.levitation_recharge * dt);

    // --- integrate -------------------------------------------------------------
    const bool was_grounded = grounded;
    move_x(vel.x * dt);
    // keep hugging the ground when walking down slopes
    if (was_grounded && vel.y >= 0 && !in.levitate) {
        for (i32 k = 0; k < m_cfg.step_height; ++k) {
            if (blocked_at(pos.x, pos.y + 1.0f)) break;
            if (!blocked_at(pos.x, pos.y + 1.0f)) {
                // only snap if solid ground is within step_height below
                bool ground_near = false;
                for (i32 d = 1; d <= m_cfg.step_height; ++d) if (blocked_at(pos.x, pos.y + (f32)d)) { ground_near = true; break; }
                if (!ground_near) break;
                pos.y += 1.0f;
            }
        }
    }
    move_y(vel.y * dt);
    grounded = blocked_at(pos.x, pos.y + 0.1f) && vel.y >= 0;
}

} // namespace vampphysics
