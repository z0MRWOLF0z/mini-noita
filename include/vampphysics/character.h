#pragma once

// Kinematic, pixel-precise character controller - how Noita moves its player
// (it does not use a rigid-body capsule): walking with automatic step-up over
// small ledges and slopes, no jump but *levitation* with a fuel meter that
// recharges on the ground, swimming, drowning, and a burning status that sets
// the world on fire.
//
// All numbers are in cells and seconds and live in CharacterConfig so they can
// be tuned against the real game in one place.

#include "vampphysics/simulation.h"

namespace vampphysics {

struct CharacterConfig {
    // hit box
    f32 width = 6.0f;
    f32 height = 14.0f;
    // ground movement (px/s, px/s^2)
    f32 walk_speed = 75.0f;
    f32 ground_accel = 900.0f;
    f32 air_accel = 450.0f;
    f32 ground_friction = 1100.0f;
    i32 step_height = 3;              // ledges up to this height are walked over
    // vertical
    f32 gravity = 900.0f;
    f32 max_fall_speed = 520.0f;
    bool jump_enabled = false;        // Noita has no jump; levitation instead
    f32 jump_speed = 230.0f;
    // levitation ("W" in Noita)
    f32 levitation_max = 3.0f;        // seconds of fuel
    f32 levitation_accel = 1900.0f;
    f32 levitation_max_speed = 140.0f;
    f32 levitation_recharge = 6.0f;   // fuel seconds per second while standing
    // liquids
    f32 swim_gravity_scale = 0.3f;
    f32 swim_drag = 4.5f;
    f32 swim_speed_scale = 0.6f;
    f32 swim_up_speed = 70.0f;
    f32 breath_max = 7.0f;            // seconds under liquid before drowning starts
    // health and hazards (hp/s)
    f32 max_health = 100.0f;
    f32 burn_dps = 9.0f;
    f32 burn_duration = 100.0f / 60.0f;   // wiki: "on fire" lasts 100 frames
    f32 stain_duration = 10.0f;           // wiki: wet / oiled / bloody / poisoned last 600 frames
    f32 poison_pct_per_s = 0.02f / 1.5f;  // wiki: ~2% max HP every 1.5 s, but poison cannot kill
    f32 oil_burn_scale = 2.5f;            // oiled characters burn longer
    f32 oil_friction_scale = 0.35f;       // ...and slip
    f32 slime_speed_scale = 0.6f;         // slimy characters are slowed
    f32 haste_speed_scale = 1.6f;
    f32 haste_duration = 20.0f;
    f32 lava_dps = 120.0f;
    f32 acid_dps = 14.0f;
    f32 drown_dps = 18.0f;
};

struct CharacterInput {
    f32 move_x = 0.0f;       // -1..1
    bool levitate = false;   // hold to fly (or swim up)
    bool jump = false;       // only if jump_enabled
    bool down = false;       // fall through / swim down
};

class Character {
public:
    Character(Simulation& sim, Vec2f feet_position, CharacterConfig cfg = {});

    void update(const CharacterInput& in, f32 dt = TICK_DT);

    // state (position is the bottom-centre of the hit box)
    Vec2f pos{};
    Vec2f vel{};
    bool grounded = false;
    bool in_liquid = false;
    bool head_under_liquid = false;
    bool burning = false;
    bool dead = false;
    f32 health = 100.0f;
    f32 levitation = 0.0f;           // seconds of fuel left
    f32 breath = 0.0f;
    f32 burn_time = 0.0f;
    f32 last_damage = 0.0f;          // damage taken in the latest update

    // Stains and statuses, in seconds remaining (Noita: 600 frames = 10 s).
    f32 wet = 0, oiled = 0, bloody = 0, slimy = 0, toxic = 0, poisoned = 0, hasted = 0;
    f32 teleport_cd = 0;
    // wet / bloody / slimy / toxic stains stop you catching fire (lava still does)
    bool fire_protected() const { return wet > 0 || bloody > 0 || slimy > 0 || toxic > 0; }

    const CharacterConfig& config() const { return m_cfg; }
    // Does the hit box at (x, y feet) overlap anything solid?
    bool blocked_at(f32 x, f32 y) const;
    void teleport(Vec2f feet) { pos = feet; vel = {0, 0}; }
    void heal(f32 amount) { health = std::min(m_cfg.max_health, health + amount); }

private:
    bool solid_cell(i32 x, i32 y) const;
    void move_x(f32 dx);
    void move_y(f32 dy);
    void sense_environment(f32 dt);

    Simulation& m_sim;
    CharacterConfig m_cfg;
};

} // namespace vampphysics
