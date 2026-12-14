#pragma once

#include "vampphysics/core.h"
#include "vampphysics/grid.h"
#include "vampphysics/material.h"
#include <vector>

namespace vampphysics {

struct AABB {
    f32 x, y, w, h;
    bool contains_point(f32 px, f32 py) const {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
    bool overlaps(const AABB& o) const {
        return x < o.x + o.w && x + w > o.x &&
               y < o.y + o.h && y + h > o.y;
    }
};

struct RigidBody {
    EntityId id = ENTITY_NONE;
    Vec2f pos{0, 0};
    Vec2f vel{0, 0};
    AABB bounds;
    f32 mass = 1.0f;
    bool solid = true;
    bool affected_by_gravity = true;
    f32 damage_on_impact = 0.0f;
    std::string tag;
};

class RigidBodySystem {
public:
    void add_body(RigidBody b);
    void remove_body(EntityId id);
    RigidBody* get_body(EntityId id);
    const std::vector<RigidBody>& bodies() const { return m_bodies; }
    std::vector<RigidBody>& bodies_mutable() { return m_bodies; }

    void step(f32 dt, const Grid& grid, const MaterialSystem& materials);

private:
    std::vector<RigidBody> m_bodies;

    void resolve_grid_collision(RigidBody& b, const Grid& grid, const MaterialSystem& materials, f32 dt);
    void apply_gravity(RigidBody& b, f32 dt);
    void integrate(RigidBody& b, f32 dt);
};

} // namespace vampphysics
