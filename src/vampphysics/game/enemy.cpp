#include "vampphysics/game/enemy.h"
#include "vampphysics/game/abilities.h"
#include "vampphysics/core.h"
#include <algorithm>
#include <cmath>

namespace vampphysics::game {

EnemySystem::EnemySystem(Simulation& sim, RigidBodySystem& bodies, AbilitySystem* abilities)
    : m_sim(sim), m_bodies(bodies), m_abilities(abilities) {}

void EnemySystem::register_def(EnemyType type, const EnemyDef& def) {
    m_defs[type] = def;
}

const EnemyDef& EnemySystem::get_def(EnemyType type) const {
    static const EnemyDef EMPTY{};
    auto it = m_defs.find(type);
    if (it != m_defs.end()) return it->second;
    return EMPTY;
}

EntityId EnemySystem::spawn(EnemyType type, const Vec2f& pos) {
    const auto& def = get_def(type);
    if (def.type == EnemyType::NONE) return ENTITY_NONE;

    Enemy e{};
    e.id = m_next_id++;
    e.type = type;
    e.pos = pos;
    e.vel = {0, 0};
    e.health = def.health;
    e.max_health = def.health;
    e.active = true;
    e.dead = false;
    e.attack_timer = 0.0f;
    e.tag = "enemy";

    // Create rigid body for collision
    RigidBody rb{};
    rb.id = e.id;
    rb.pos = pos;
    rb.bounds = {pos.x - def.radius, pos.y - def.radius, def.radius * 2, def.radius * 2};
    rb.mass = 1.0f;
    rb.solid = true;
    rb.affected_by_gravity = !def.flying;
    rb.tag = "enemy";
    m_bodies.add_body(rb);

    m_enemies.push_back(std::move(e));
    return e.id;
}

void EnemySystem::update(f32 dt, const Vec2f& player_pos, const Grid& grid) {
    for (auto& e : m_enemies) {
        if (!e.active || e.dead) continue;

        e.attack_timer = std::max(0.0f, e.attack_timer - dt);

        switch (e.type) {
        case EnemyType::GROUND_PURSUER:
            update_ground_pursuer(e, player_pos, dt, grid);
            break;
        case EnemyType::FLYING_HOVER:
            update_flying_hover(e, player_pos, dt, grid);
            break;
        case EnemyType::RANGED_SHOOTER:
            update_ranged_shooter(e, player_pos, dt, grid);
            break;
        default: break;
        }

        // Apply gravity if not flying
        const auto& def = get_def(e.type);
        if (!def.flying) {
            // Simple: enemy body is updated by rigid body system separately
            // For now, just update position directly
            e.pos = e.pos + e.vel * dt;
        } else {
            e.pos = e.pos + e.vel * dt;
        }

        // Update rigid body position
        RigidBody* rb = m_bodies.get_body(e.id);
        if (rb) {
            rb->pos = e.pos;
            rb->bounds.x = e.pos.x - def.radius;
            rb->bounds.y = e.pos.y - def.radius;
        }

        // Damage from environment (fire, lava, acid)
        i32 px = (i32)std::floor(e.pos.x);
        i32 py = (i32)std::floor(e.pos.y);
        if (grid.in_bounds(px, py)) {
            Cell cell = grid.cell(px, py);
            MaterialId fire = m_sim.materials().find_by_name("FIRE");
            MaterialId lava = m_sim.materials().find_by_name("LAVA");
            MaterialId acid = m_sim.materials().find_by_name("ACID");
            if (cell.material == fire || cell.material == lava) {
                enemy_take_damage(e, 15.0f * dt);
            } else if (cell.material == acid) {
                enemy_take_damage(e, 8.0f * dt);
            }
        }

        // Remove dead enemies
        if (e.health <= 0.0f) {
            e.dead = true;
            e.active = false;
        }
    }

    // Clean up dead enemies
    m_enemies.erase(std::remove_if(m_enemies.begin(), m_enemies.end(),
        [](const Enemy& e) { return !e.active; }), m_enemies.end());
}

void EnemySystem::update_ground_pursuer(Enemy& e, const Vec2f& player_pos, f32 dt, const Grid& grid) {
    const auto& def = get_def(e.type);
    Vec2f dir = player_pos - e.pos;
    f32 dist = dir.length();
    if (dist > 5.0f && dist < def.detection_range) {
        dir = dir.normalized();
        e.vel = dir * def.speed;
    } else {
        e.vel = {0, 0};
    }
}

void EnemySystem::update_flying_hover(Enemy& e, const Vec2f& player_pos, f32 dt, const Grid& grid) {
    const auto& def = get_def(e.type);
    Vec2f dir = player_pos - e.pos;
    f32 dist = dir.length();
    if (dist > 20.0f && dist < def.detection_range) {
        dir = dir.normalized();
        // Flying enemies move slower and bob
        f32 bob = std::sin(m_sim.time() * 3.0f) * 20.0f;
        dir.y += bob * 0.1f;
        e.vel = dir.normalized() * (def.speed * 0.7f);
    } else {
        // Hover in place
        e.vel = {0, std::sin(m_sim.time() * 2.0f) * 30.0f};
    }
}

void EnemySystem::update_ranged_shooter(Enemy& e, const Vec2f& player_pos, f32 dt, const Grid& grid) {
    const auto& def = get_def(e.type);
    Vec2f dir = player_pos - e.pos;
    f32 dist = dir.length();

    if (dist < def.detection_range && dist > 80.0f) {
        // Keep distance
        Vec2f away = -dir.normalized();
        e.vel = away * (def.speed * 0.5f);

        // Shoot at player
        if (e.attack_timer <= 0.0f && can_see_player(e.pos, player_pos, grid)) {
            if (m_abilities) {
                m_abilities->fire(AbilityId::FIREBOLT, e.pos, dir.normalized(), e.id);
            }
            e.attack_timer = def.attack_cooldown;
        }
    } else if (dist <= 80.0f) {
        // Back away
        Vec2f away = -dir.normalized();
        e.vel = away * def.speed;
    } else {
        e.vel = {0, 0};
    }
}

bool EnemySystem::can_see_player(const Vec2f& from, const Vec2f& to, const Grid& grid) {
    // Simple line-of-sight: check cells along the line for solids
    f32 dx = to.x - from.x;
    f32 dy = to.y - from.y;
    f32 dist = std::sqrt(dx * dx + dy * dy);
    int steps = (i32)(dist / 4.0f);
    if (steps <= 0) return true;
    for (int i = 0; i <= steps; ++i) {
        f32 t = (f32)i / (f32)steps;
        i32 cx = (i32)std::floor(from.x + dx * t);
        i32 cy = (i32)std::floor(from.y + dy * t);
        if (grid.in_bounds(cx, cy)) {
            Cell c = grid.cell(cx, cy);
            if (c.material != MATERIAL_NONE) {
                const auto& props = m_sim.materials()[c.material];
                if (props.solid) return false;
            }
        }
    }
    return true;
}

void EnemySystem::damage(EntityId id, f32 amount) {
    for (auto& e : m_enemies) {
        if (e.id == id && !e.dead) {
            enemy_take_damage(e, amount);
            break;
        }
    }
}

bool EnemySystem::check_player_collision(const Vec2f& player_pos, f32 player_radius, f32& out_damage) {
    out_damage = 0.0f;
    for (const auto& e : m_enemies) {
        if (!e.active || e.dead) continue;
        const auto& def = get_def(e.type);
        f32 dx = e.pos.x - player_pos.x;
        f32 dy = e.pos.y - player_pos.y;
        f32 dist = std::sqrt(dx * dx + dy * dy);
        if (dist < player_radius + def.radius) {
            out_damage = def.damage;
            return true;
        }
    }
    return false;
}

void EnemySystem::enemy_take_damage(Enemy& e, f32 amount) {
    e.health -= amount;
    if (e.health <= 0.0f) {
        e.dead = true;
        e.active = false;
    }
}

} // namespace vampphysics::game
