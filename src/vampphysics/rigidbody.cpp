#include "vampphysics/rigidbody.h"
#include "vampphysics/grid.h"
#include "vampphysics/material.h"
#include <algorithm>

namespace vampphysics {

void RigidBodySystem::add_body(RigidBody b) {
    m_bodies.push_back(std::move(b));
}

void RigidBodySystem::remove_body(EntityId id) {
    m_bodies.erase(std::remove_if(m_bodies.begin(), m_bodies.end(),
        [id](const RigidBody& b) { return b.id == id; }), m_bodies.end());
}

RigidBody* RigidBodySystem::get_body(EntityId id) {
    for (auto& b : m_bodies) if (b.id == id) return &b;
    return nullptr;
}

void RigidBodySystem::apply_gravity(RigidBody& b, f32 dt) {
    if (b.affected_by_gravity) {
        b.vel.y += GRAVITY * dt;
    }
}

void RigidBodySystem::integrate(RigidBody& b, f32 dt) {
    b.pos = b.pos + b.vel * dt;
}

void RigidBodySystem::resolve_grid_collision(RigidBody& b, const Grid& grid, const MaterialSystem& materials, f32 dt) {
    i32 left = (i32)std::floor(b.bounds.x);
    i32 right = (i32)std::floor(b.bounds.x + b.bounds.w);
    i32 top = (i32)std::floor(b.bounds.y);
    i32 bottom = (i32)std::floor(b.bounds.y + b.bounds.h);

    f32 penetration = 0.0f;
    Vec2f push{0, 0};

    for (i32 y = top; y <= bottom; ++y) {
        for (i32 x = left; x <= right; ++x) {
            const Cell& c = grid.cell(x, y);
            if (c.material == MATERIAL_NONE) continue;
            const auto& props = materials[c.material];
            if (props.type != CellType::Solid) continue;

            f32 cx = (f32)x, cy = (f32)y;
            f32 overlap_x = std::min(b.bounds.x + b.bounds.w, cx + 1.0f) - std::max(b.bounds.x, cx);
            f32 overlap_y = std::min(b.bounds.y + b.bounds.h, cy + 1.0f) - std::max(b.bounds.y, cy);
            if (overlap_x > 0 && overlap_y > 0) {
                if (overlap_x < overlap_y) {
                    f32 dir = (b.pos.x < cx + 0.5f) ? -1.0f : 1.0f;
                    f32 p = overlap_x;
                    if (p > penetration) { penetration = p; push = {dir * p, 0}; }
                } else {
                    f32 dir = (b.pos.y < cy + 0.5f) ? -1.0f : 1.0f;
                    f32 p = overlap_y;
                    if (p > penetration) { penetration = p; push = {0, dir * p}; }
                }
            }
        }
    }

    if (penetration > 0) {
        b.pos = b.pos + push;
        b.bounds.x = b.pos.x - b.bounds.w * 0.5f;
        b.bounds.y = b.pos.y - b.bounds.h * 0.5f;
        if (push.x != 0) b.vel.x = 0;
        if (push.y != 0) b.vel.y = 0;
    }
}

void RigidBodySystem::step(f32 dt, const Grid& grid, const MaterialSystem& materials) {
    for (auto& b : m_bodies) {
        apply_gravity(b, dt);
        integrate(b, dt);
        resolve_grid_collision(b, grid, materials, dt);
    }
}

} // namespace vampphysics
