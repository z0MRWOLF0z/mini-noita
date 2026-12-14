#pragma once

#include "vampphysics/core.h"
#include "vampphysics/simulation.h"
#include "vampphysics/rigidbody.h"
#include <vector>
#include <string>
#include <cstdint>

namespace vampphysics::game {

class AbilitySystem; // forward declaration

enum class EnemyType : u8 {
    NONE = 0,
    GROUND_PURSUER,   // walks toward player, contact damage
    FLYING_HOVER,     // floats, dives at player
    RANGED_SHOOTER,   // stays back, shoots projectiles
    COUNT
};

struct EnemyDef {
    EnemyType type = EnemyType::NONE;
    std::string name;
    f32 health = 30.0f;
    f32 speed = 80.0f;
    f32 damage = 10.0f;
    f32 radius = 10.0f;
    f32 detection_range = 150.0f;
    f32 attack_cooldown = 1.0f;
    Color color{255, 255, 255, 255};
    bool flying = false;
    bool ranged = false;
    f32 projectile_speed = 200.0f;
};

struct Enemy {
    EntityId id = ENTITY_NONE;
    EnemyType type = EnemyType::NONE;
    Vec2f pos{0, 0};
    Vec2f vel{0, 0};
    f32 health = 30.0f;
    f32 max_health = 30.0f;
    bool active = true;
    bool dead = false;
    f32 attack_timer = 0.0f;
    f32 target_angle = 0.0f;
    std::string tag;
};

class EnemySystem {
public:
    EnemySystem(Simulation& sim, RigidBodySystem& bodies, AbilitySystem* abilities = nullptr);

    void register_def(EnemyType type, const EnemyDef& def);
    const EnemyDef& get_def(EnemyType type) const;

    // Spawn an enemy at a world position
    EntityId spawn(EnemyType type, const Vec2f& pos);

    // Update all enemies
    void update(f32 dt, const Vec2f& player_pos, const Grid& grid);

    // Apply damage to an enemy
    void damage(EntityId id, f32 amount);

    const std::vector<Enemy>& enemies() const { return m_enemies; }

    // Check if player is touching any enemy (contact damage)
    bool check_player_collision(const Vec2f& player_pos, f32 player_radius, f32& out_damage);

private:
    Simulation& m_sim;
    RigidBodySystem& m_bodies;
    AbilitySystem* m_abilities;
    std::unordered_map<EnemyType, EnemyDef> m_defs;
    std::vector<Enemy> m_enemies;
    u32 m_next_id = 100;

    void update_ground_pursuer(Enemy& e, const Vec2f& player_pos, f32 dt, const Grid& grid);
    void update_flying_hover(Enemy& e, const Vec2f& player_pos, f32 dt, const Grid& grid);
    void update_ranged_shooter(Enemy& e, const Vec2f& player_pos, f32 dt, const Grid& grid);
    bool can_see_player(const Vec2f& from, const Vec2f& to, const Grid& grid);
    void enemy_take_damage(Enemy& e, f32 amount);
};

} // namespace vampphysics::game
