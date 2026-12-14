#pragma once

#include "vampphysics/core.h"
#include "vampphysics/grid.h"
#include "vampphysics/material.h"
#include <functional>
#include <string>
#include <vector>
#include <cstdint>

namespace vampphysics {

struct Event {
    enum Type : u8 {
        CELL_CHANGED,
        CELL_IGNITED,
        BODY_ENTERED,
        BODY_LEFT,
        PLAYER_DIED,
        CAPSULE_TRIGGERED,
        CUSTOM,
        EXPLOSION,
        CELL_BURNED_OUT,
    } type = CUSTOM;
    Vec2i pos{};
    MaterialId material = MATERIAL_NONE;
    f32 value = 0.0f;
    EntityId entity = ENTITY_NONE;
    std::string label;
    TickId tick = 0;
};

// A single pixel in flight (Noita: thrown sand, explosion debris, spell
// projectiles that carry a material). It leaves the grid, flies ballistically
// and is written back into the grid where it lands.
struct Particle {
    Vec2f pos{};
    Vec2f vel{};
    MaterialId material = MATERIAL_NONE;
    u16 life = 600;        // frames before it settles where it is
    bool on_fire = false;
    bool ignites = false;  // ignites flammable things it hits
    u8 variant = 0;
};

struct ExplosionDesc {
    Vec2i center{};
    i32   radius = 12;
    f32   power  = 5.0f;     // compared against material durability (0..14)
    f32   fire   = 0.25f;    // chance of leaving flames in the crater
    f32   debris = 0.35f;    // fraction of broken terrain thrown as debris
    bool  push_bodies = true;
};

struct SimStats {
    u32 cells_updated = 0;
    u32 active_chunks = 0;
    u32 particles = 0;
    u32 particles_lost = 0;   // flying pixels that found no free cell (diagnostic)
};

class Simulation {
public:
    Simulation();
    Simulation(i32 width, i32 height);

    Grid& grid() { return m_grid; }
    const Grid& grid() const { return m_grid; }
    MaterialSystem& materials() { return m_materials; }
    const MaterialSystem& materials() const { return m_materials; }

    TickId tick() const { return m_tick; }
    f32 time() const { return (f32)m_tick * TICK_DT; }

    // Advance by wall-clock `dt`; runs 0..MAX_SUBSTEPS fixed 1/60 s frames.
    void step(f32 dt);
    // Run exactly one simulation frame (1/60 s).
    void advance();

    void set_seed(u64 seed) { m_seed = seed; m_rng.reseed(seed); }
    void set_threads(i32 n) { m_threads = n < 1 ? 1 : n; }
    i32 threads() const { return m_threads; }

    // --- editing --------------------------------------------------------------
    // `temperature` is accepted for the older API: a value >= 500 sets burnable
    // pixels on fire (Noita itself has no per-pixel temperature).
    void set_pixel(i32 x, i32 y, MaterialId mat, f32 temperature = 20.0f);
    MaterialId pixel_material(i32 x, i32 y) const;
    void ignite(i32 x, i32 y);
    Cell make_cell(MaterialId mat);                  // fresh cell with correct hp/flags
    void fill_circle(i32 cx, i32 cy, i32 r, MaterialId mat);
    void fill_rect(i32 x0, i32 y0, i32 x1, i32 y1, MaterialId mat);

    // --- dynamics -----------------------------------------------------------
    void explode(const ExplosionDesc& d);
    void spawn_particle(const Particle& p);
    // Throw `count` pixels of `mat` from (x,y) with velocity (vx,vy) +/- spread.
    void emit(f32 x, f32 y, f32 vx, f32 vy, MaterialId mat, i32 count, f32 spread = 0.5f, bool on_fire = false);
    const std::vector<Particle>& particles() const { return m_particles; }

    // Called whenever an explosion happens (rigid bodies use this to get shoved).
    using ExplosionCallback = std::function<void(const ExplosionDesc&)>;
    void on_explosion(ExplosionCallback cb) { m_explosion_cbs.push_back(std::move(cb)); }

    // Runs once per frame after the cellular automaton and particles (rigid bodies use it).
    void add_post_step_hook(std::function<void()> fn) { m_post_hooks.push_back(std::move(fn)); }

    using EventCallback = std::function<void(const Event&)>;
    void on_event(EventCallback cb);
    void emit_event(Event e);

    const SimStats& stats() const { return m_stats; }

    // Used by rigid body system: cells flagged FLAG_BODY are skipped by the CA.
    Rng& rng() { return m_rng; }

private:
    friend class ChunkUpdater;
    struct ChunkCtx;

    void run_chunks(u8 stamp);
    void update_particles();
    void process_explosion(const ExplosionDesc& d);

    Grid m_grid;
    MaterialSystem m_materials;
    TickId m_tick = 0;
    u64 m_seed = 42;
    Rng m_rng{42};
    i32 m_threads = 1;
    f32 m_accumulator = 0.0f;
    bool m_in_advance = false;

    std::vector<EventCallback> m_event_listeners;
    std::vector<ExplosionCallback> m_explosion_cbs;
    std::vector<std::function<void()>> m_post_hooks;
    std::vector<Event> m_pending_events;
    std::vector<ExplosionDesc> m_pending_explosions;
    std::vector<Particle> m_particles;
    SimStats m_stats;
};

} // namespace vampphysics
