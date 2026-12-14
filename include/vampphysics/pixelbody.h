#pragma once

// Pixel rigid bodies, the way Noita does them ("Exploring the Tech and Design of
// Noita", GDC 2019): a physics object is a small bitmap of real material
// pixels. Its collision shape is generated from the bitmap (marching squares ->
// simplify -> triangulate -> Box2D polygons) and the bitmap is stamped into the
// cell grid every frame so that fluids, fire, acid and explosions interact with
// it as with any other pixels. Destroy pixels and the body splits apart.

#include "vampphysics/simulation.h"
#include <memory>
#include <unordered_map>
#include <vector>

class b2World;
class b2Body;

namespace vampphysics {

// ---- shape generation (usable on its own, and unit tested) ---------------
struct Tri { f32 x[3], y[3]; };

// `mask` is w*h, non-zero = solid. Returns triangles in mask pixel coordinates
// (pixel (i,j) covers [i,i+1) x [j,j+1)). Holes are filled. Outlines are simplified
// with Ramer-Douglas-Peucker using `epsilon` pixels.
std::vector<Tri> triangulate_mask(const std::vector<u8>& mask, i32 w, i32 h, f32 epsilon = 0.75f);

struct PixelBodyConfig {
    f32 pixels_per_meter = 10.0f;
    f32 gravity_px = 620.0f;       // px / s^2 (about the same as falling sand)
    f32 liquid_density_scale = 0.25f; // liquid density (water = 4.0) -> body density units (water = 1.0)
    i32 terrain_block = 32;        // static collision is built in blocks of this size
    i32 terrain_margin = 14;       // ... around any awake body
    i32 min_fragment = 4;          // fragments smaller than this crumble away
};

using BodyId = u32;
constexpr BodyId BODY_NONE = 0;

struct PixelBodyInfo {
    BodyId id = BODY_NONE;
    Vec2f position{};     // world position of the centre of mass, in cells
    f32 angle = 0.0f;     // radians
    Vec2f velocity{};     // px / s
    f32 angular_velocity = 0.0f;
    i32 pixel_count = 0;
    bool awake = true;
};

class PixelBodySystem {
public:
    explicit PixelBodySystem(Simulation& sim, PixelBodyConfig cfg = {});
    ~PixelBodySystem();
    PixelBodySystem(const PixelBodySystem&) = delete;
    PixelBodySystem& operator=(const PixelBodySystem&) = delete;

    // Create from a bitmap: `pix` is w*h material ids (0 = empty). `pos` is where
    // the bitmap's top-left corner goes in the world.
    BodyId spawn(Vec2f top_left, i32 w, i32 h, const std::vector<MaterialId>& pix, f32 angle = 0.0f);
    BodyId spawn_rect(i32 x, i32 y, i32 w, i32 h, MaterialId mat);
    BodyId spawn_disc(i32 cx, i32 cy, i32 r, MaterialId mat);
    // Cut a region of static terrain out of the world and make it a body.
    BodyId extract_region(i32 x0, i32 y0, i32 x1, i32 y1);

    void remove(BodyId id);
    size_t body_count() const { return m_bodies.size(); }
    std::vector<PixelBodyInfo> bodies() const;
    bool info(BodyId id, PixelBodyInfo& out) const;

    void apply_impulse(BodyId id, Vec2f impulse_px, Vec2f at_world);
    void set_velocity(BodyId id, Vec2f v_px_per_s);
    // Remove body pixels within a circle (digging, bullets). Returns pixels removed.
    i32 carve(Vec2f center, f32 radius);

    // Runs automatically after each Simulation frame once attached (done in ctor).
    void step();

    i32 terrain_blocks() const { return (i32)m_terrain.size(); }
    u64 terrain_rebuilds() const { return m_terrain_rebuilds; }   // diagnostic
    const PixelBodyConfig& config() const { return m_cfg; }

private:
    struct Body;
    struct Terrain;
    void erase_all();
    void draw_all();
    void erase(Body& b);
    void draw(Body& b);
    void build_shapes(Body& b);
    void rebuild_or_split(Body& b);
    void update_terrain();
    void on_explosion(const ExplosionDesc& d);
    Body* find(BodyId id);
    const Body* find(BodyId id) const;
    BodyId create(Vec2f center_world, f32 angle, i32 w, i32 h, std::vector<MaterialId> pix,
                  std::vector<u8> variant, std::vector<u16> hp, std::vector<u8> flags, Vec2f vel, f32 angvel);
    void displace(i32 x, i32 y);
    void apply_fluids(Body& b);

    Simulation& m_sim;
    PixelBodyConfig m_cfg;
    std::unique_ptr<b2World> m_world;
    std::vector<std::unique_ptr<Body>> m_bodies;
    std::unordered_map<i64, std::unique_ptr<Terrain>> m_terrain;
    BodyId m_next_id = 1;
    u64 m_terrain_rebuilds = 0;
};

} // namespace vampphysics
