#pragma once

#include "vampphysics/core.h"
#include "vampphysics/simulation.h"
#include "vampphysics/material.h"
#include "vampphysics/rigidbody.h"
#include <vector>
#include <string>
#include <unordered_map>
#include <functional>

namespace vampphysics::game {

enum class AbilityId : u8 {
    NONE = 0,
    FIREBOLT,
    WATER_BLAST,
    ICE_SHARD,
    OIL_SLICK,
    EXPLOSION,
    DIG_BLAST,
    HEAL_MIST,
    COUNT
};

struct AbilityDef {
    AbilityId id = AbilityId::NONE;
    std::string name;
    f32 cooldown = 0.5f;        // seconds
    f32 cost = 0.0f;            // mana/energy cost
    f32 range = 200.0f;         // pixels
    f32 projectile_speed = 400.0f;
    f32 damage = 10.0f;
    f32 radius = 30.0f;
    MaterialId emit_material = MATERIAL_NONE;
    f32 emit_temp = 20.0f;
    bool thermal = false;       // heat effect
    f32 heat_amount = 0.0f;
    bool impulse = false;       // knockback
    f32 impulse_force = 0.0f;
    f32 lifetime = 2.0f;        // projectile lifetime
    u32 max_particles = 20;
};

struct Projectile {
    EntityId id = ENTITY_NONE;
    Vec2f pos{0, 0};
    Vec2f vel{0, 0};
    AbilityId source = AbilityId::NONE;
    f32 life = 0.0f;
    f32 max_life = 2.0f;
    bool active = false;
    f32 radius = 4.0f;
};

class AbilitySystem {
public:
    AbilitySystem(Simulation& sim, RigidBodySystem& bodies);

    void register_ability(AbilityId id, const AbilityDef& def);
    const AbilityDef& get(AbilityId id) const;

    // Fire an ability from a world position in a direction
    bool fire(AbilityId id, const Vec2f& origin, const Vec2f& direction, EntityId owner = ENTITY_NONE);

    // Update all projectiles
    void update(f32 dt, const Grid& grid, const MaterialSystem& materials);

    // Get active projectiles
    const std::vector<Projectile>& projectiles() const { return m_projectiles; }

    // Cooldown tracking
    bool is_ready(AbilityId id, f32 current_time) const;
    void set_cooldown(AbilityId id, f32 current_time);

private:
    Simulation& m_sim;
    RigidBodySystem& m_bodies;
    std::unordered_map<AbilityId, AbilityDef> m_defs;
    std::vector<Projectile> m_projectiles;
    std::unordered_map<AbilityId, f32> m_cooldowns; // time when ready again

    void spawn_projectile(AbilityId id, const Vec2f& origin, const Vec2f& vel, EntityId owner);
    void apply_impact(Projectile& p);
    void apply_area_effect(const Vec2f& center, const AbilityDef& def);
};

} // namespace vampphysics::game
