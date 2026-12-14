#include "vampphysics/game/abilities.h"
#include "vampphysics/core.h"
#include <algorithm>
#include <cmath>

namespace vampphysics::game {

AbilitySystem::AbilitySystem(Simulation& sim, RigidBodySystem& bodies)
    : m_sim(sim), m_bodies(bodies)
{
    // Register default abilities
    AbilityDef firebolt{};
    firebolt.id = AbilityId::FIREBOLT;
    firebolt.name = "Firebolt";
    firebolt.cooldown = 0.4f;
    firebolt.cost = 10.0f;
    firebolt.range = 250.0f;
    firebolt.projectile_speed = 450.0f;
    firebolt.damage = 15.0f;
    firebolt.radius = 24.0f;
    firebolt.emit_material = sim.materials().find_by_name("FIRE");
    firebolt.emit_temp = 600.0f;
    firebolt.thermal = true;
    firebolt.heat_amount = 200.0f;
    firebolt.lifetime = 1.5f;
    register_ability(AbilityId::FIREBOLT, firebolt);

    AbilityDef water{};
    water.id = AbilityId::WATER_BLAST;
    water.name = "Water Blast";
    water.cooldown = 0.5f;
    water.cost = 15.0f;
    water.range = 200.0f;
    water.projectile_speed = 350.0f;
    water.damage = 5.0f;
    water.radius = 28.0f;
    water.emit_material = sim.materials().find_by_name("WATER");
    water.emit_temp = 20.0f;
    water.lifetime = 2.0f;
    register_ability(AbilityId::WATER_BLAST, water);

    AbilityDef ice{};
    ice.id = AbilityId::ICE_SHARD;
    ice.name = "Ice Shard";
    ice.cooldown = 0.6f;
    ice.cost = 20.0f;
    ice.range = 220.0f;
    ice.projectile_speed = 380.0f;
    ice.damage = 20.0f;
    ice.radius = 20.0f;
    ice.emit_material = sim.materials().find_by_name("ICE");
    ice.emit_temp = -5.0f;
    ice.lifetime = 1.5f;
    register_ability(AbilityId::ICE_SHARD, ice);

    AbilityDef oil{};
    oil.id = AbilityId::OIL_SLICK;
    oil.name = "Oil Slick";
    oil.cooldown = 0.8f;
    oil.cost = 10.0f;
    oil.range = 180.0f;
    oil.projectile_speed = 300.0f;
    oil.damage = 0.0f;
    oil.radius = 32.0f;
    oil.emit_material = sim.materials().find_by_name("OIL");
    oil.emit_temp = 20.0f;
    oil.lifetime = 2.0f;
    register_ability(AbilityId::OIL_SLICK, oil);

    AbilityDef explosion{};
    explosion.id = AbilityId::EXPLOSION;
    explosion.name = "Explosion";
    explosion.cooldown = 1.5f;
    explosion.cost = 40.0f;
    explosion.range = 150.0f;
    explosion.damage = 60.0f;
    explosion.radius = 60.0f;
    explosion.emit_material = sim.materials().find_by_name("FIRE");
    explosion.emit_temp = 800.0f;
    explosion.thermal = true;
    explosion.heat_amount = 400.0f;
    explosion.impulse = true;
    explosion.impulse_force = 600.0f;
    explosion.lifetime = 0.5f;
    register_ability(AbilityId::EXPLOSION, explosion);

    AbilityDef dig{};
    dig.id = AbilityId::DIG_BLAST;
    dig.name = "Dig Blast";
    dig.cooldown = 0.7f;
    dig.cost = 5.0f;
    dig.range = 200.0f;
    dig.projectile_speed = 400.0f;
    dig.damage = 5.0f;
    dig.radius = 16.0f;
    dig.lifetime = 1.0f;
    register_ability(AbilityId::DIG_BLAST, dig);

    AbilityDef heal{};
    heal.id = AbilityId::HEAL_MIST;
    heal.name = "Heal Mist";
    heal.cooldown = 1.0f;
    heal.cost = 25.0f;
    heal.range = 180.0f;
    heal.damage = -25.0f; // negative = heal
    heal.radius = 40.0f;
    heal.emit_material = sim.materials().find_by_name("STEAM");
    heal.emit_temp = 40.0f;
    heal.lifetime = 1.5f;
    register_ability(AbilityId::HEAL_MIST, heal);
}

void AbilitySystem::register_ability(AbilityId id, const AbilityDef& def) {
    m_defs[id] = def;
}

const AbilityDef& AbilitySystem::get(AbilityId id) const {
    static const AbilityDef EMPTY{};
    auto it = m_defs.find(id);
    if (it != m_defs.end()) return it->second;
    return EMPTY;
}

bool AbilitySystem::is_ready(AbilityId id, f32 current_time) const {
    auto it = m_cooldowns.find(id);
    if (it == m_cooldowns.end()) return true;
    return current_time >= it->second;
}

void AbilitySystem::set_cooldown(AbilityId id, f32 current_time) {
    auto it = m_defs.find(id);
    if (it != m_defs.end()) {
        m_cooldowns[id] = current_time + it->second.cooldown;
    }
}

bool AbilitySystem::fire(AbilityId id, const Vec2f& origin, const Vec2f& direction, EntityId owner) {
    if (!is_ready(id, m_sim.time())) return false;
    const auto& def = get(id);
    if (def.id == AbilityId::NONE) return false;

    Vec2f dir = direction.normalized();
    Vec2f vel = dir * def.projectile_speed;
    spawn_projectile(id, origin, vel, owner);
    set_cooldown(id, m_sim.time());
    return true;
}

void AbilitySystem::spawn_projectile(AbilityId id, const Vec2f& origin, const Vec2f& vel, EntityId owner) {
    Projectile p{};
    p.id = (EntityId)m_projectiles.size() + 1000;
    p.pos = origin;
    p.vel = vel;
    p.source = id;
    p.life = 0.0f;
    p.max_life = get(id).lifetime;
    p.active = true;
    p.radius = get(id).radius;
    m_projectiles.push_back(std::move(p));
}

void AbilitySystem::update(f32 dt, const Grid& grid, const MaterialSystem& materials) {
    for (auto& p : m_projectiles) {
        if (!p.active) continue;

        p.life += dt;
        if (p.life >= p.max_life) {
            p.active = false;
            apply_impact(p);
            continue;
        }

        p.pos = p.pos + p.vel * dt;

        // Check collision with grid
        i32 cx = (i32)std::floor(p.pos.x);
        i32 cy = (i32)std::floor(p.pos.y);
        if (grid.in_bounds(cx, cy)) {
            Cell c = grid.cell(cx, cy);
            if (c.material != MATERIAL_NONE && materials[c.material].solid) {
                p.active = false;
                apply_impact(p);
                continue;
            }
        }

        // Check collision with bodies
        for (auto& b : m_bodies.bodies()) {
            if (b.id == ENTITY_NONE) continue;
            f32 dx = b.pos.x - p.pos.x;
            f32 dy = b.pos.y - p.pos.y;
            f32 dist = std::sqrt(dx * dx + dy * dy);
            if (dist < b.bounds.w * 0.5f + p.radius) {
                p.active = false;
                apply_impact(p);
                // Damage body
                if (get(p.source).damage != 0.0f) {
                    // Body damage handled elsewhere
                }
                break;
            }
        }
    }

    // Remove inactive projectiles
    m_projectiles.erase(std::remove_if(m_projectiles.begin(), m_projectiles.end(),
        [](const Projectile& p) { return !p.active; }), m_projectiles.end());
}

void AbilitySystem::apply_impact(Projectile& p) {
    const auto& def = get(p.source);
    Vec2f center = p.pos;

    // Emit material
    if (def.emit_material != MATERIAL_NONE) {
        i32 r = (i32)def.radius;
        for (i32 dy = -r; dy <= r; ++dy) {
            for (i32 dx = -r; dx <= r; ++dx) {
                f32 dist = std::sqrt((f32)(dx*dx + dy*dy));
                if (dist > r) continue;
                i32 tx = (i32)std::floor(center.x) + dx;
                i32 ty = (i32)std::floor(center.y) + dy;
                if (m_sim.grid().in_bounds(tx, ty)) {
                    // For non-solid emit, replace air or weak cells
                    Cell cur = m_sim.grid().cell(tx, ty);
                    if (cur.material == MATERIAL_NONE || cur.material == m_sim.materials().find_by_name("AIR")) {
                        m_sim.set_pixel(tx, ty, def.emit_material, def.emit_temp);
                    }
                }
            }
        }
    }

    // Thermal effect
    if (def.thermal) {
        i32 r = (i32)def.radius;
        for (i32 dy = -r; dy <= r; ++dy) {
            for (i32 dx = -r; dx <= r; ++dx) {
                f32 dist = std::sqrt((f32)(dx*dx + dy*dy));
                if (dist > r) continue;
                i32 tx = (i32)std::floor(center.x) + dx;
                i32 ty = (i32)std::floor(center.y) + dy;
                if (m_sim.grid().in_bounds(tx, ty)) {
                    // Noita has no temperature field: heat ignites burnable pixels and
                    // melts meltable ones; cold puts fires out and cools lava to rock.
                    const Cell& c = m_sim.grid().cell(tx, ty);
                    if (c.material == MATERIAL_NONE) continue;
                    const auto& mp = m_sim.materials()[c.material];
                    if (def.heat_amount > 0.0f) {
                        if (mp.has_tag(TAG_WATER)) m_sim.set_pixel(tx, ty, m_sim.materials().find_by_name("steam"));
                        else if (mp.burnable) m_sim.ignite(tx, ty);
                        else if (mp.has_tag(TAG_MELTABLE) && mp.melts_to != MATERIAL_NONE) m_sim.set_pixel(tx, ty, mp.melts_to);
                    } else if (def.heat_amount < 0.0f) {
                        if (mp.has_tag(TAG_WATER)) m_sim.set_pixel(tx, ty, m_sim.materials().find_by_name("ice"));
                        else if (c.material == m_sim.materials().find_by_name("lava")) m_sim.set_pixel(tx, ty, m_sim.materials().find_by_name("rock"));
                        else if (c.flags & FLAG_ON_FIRE) { Cell n = c; n.flags &= (u8)~FLAG_ON_FIRE; m_sim.grid().set_cell(tx, ty, n); }
                    }
                }
            }
        }
    }

    // Impulse on bodies
    if (def.impulse) {
        for (auto& b : m_bodies.bodies_mutable()) {
            f32 dx = b.pos.x - center.x;
            f32 dy = b.pos.y - center.y;
            f32 dist = std::sqrt(dx * dx + dy * dy);
            if (dist < def.radius && dist > 0) {
                Vec2f dir = {dx / dist, dy / dist};
                b.vel = b.vel + dir * (def.impulse_force / (1.0f + dist * 0.01f));
            }
        }
    }
}

} // namespace vampphysics::game
