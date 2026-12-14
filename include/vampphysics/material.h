#pragma once

#include "vampphysics/core.h"
#include "vampphysics/grid.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace vampphysics {

// Noita's four cell types, plus "powder" (Noita: cell_type="liquid" with
// liquid_sand=1) which we model explicitly because it behaves differently.
enum class CellType : u8 { Air, Solid, Powder, Liquid, Gas, Fire };

// Material tags. Reactions can match on tags ("[meltable]", "[extinguish]" ...)
// exactly like Noita's <Reaction input_cell1="[tag]">.
enum MaterialTag : u32 {
    TAG_NONE       = 0,
    TAG_HEAT       = 1u << 0,   // fire, lava, burning stuff: melts things, ignites things
    TAG_EXTINGUISH = 1u << 1,   // water-like: puts out fire
    TAG_CORRODIBLE = 1u << 2,   // acid eats this
    TAG_MELTABLE   = 1u << 3,   // converts to `melts_to` when touched by TAG_HEAT
    TAG_WATER      = 1u << 4,
    TAG_BODY       = 1u << 5,   // may be turned into a rigid body (Noita: "box2d" tag)
    TAG_METAL      = 1u << 6,
    TAG_ORGANIC    = 1u << 7,
    TAG_ACID       = 1u << 8,
    TAG_EXPLOSIVE  = 1u << 9,
    TAG_IMPURE     = 1u << 10,  // purifying powder turns these into water
    TAG_POISON     = 1u << 11,
    TAG_SLIME      = 1u << 12,
    TAG_POWDER     = 1u << 13,  // set automatically for every powder
    TAG_MAGIC      = 1u << 14,  // magical liquids
    TAG_BLOOD      = 1u << 15,
};

// Per-material procedural texture drawn on top of the base colour (Noita ships
// extra images for these in data/materials_gfx; we synthesize equivalents).
enum Tex : u8 { TEX_NONE = 0, TEX_ROCK, TEX_BRICK, TEX_WOOD, TEX_METAL, TEX_CRYSTAL, TEX_SPARKLE, TEX_GRAIN,
                TEX_LAVA, TEX_BUBBLE, TEX_ICE, TEX_SNOW, TEX_MOSS, TEX_EMBER, TEX_FLESH, TEX_WATER, TEX_COUNT };

// What a material leaves on a character that touches it (Noita "stains").
enum Stain : u8 { STAIN_NONE = 0, STAIN_WET, STAIN_OIL, STAIN_BLOOD, STAIN_SLIME, STAIN_TOXIC };

// Magical effect applied to a character submerged in the material.
enum BodyEffect : u8 { FX_NONE = 0, FX_HEAL, FX_TELEPORT, FX_SPEED, FX_LEVITATE };

constexpr MaterialId MAT_KEEP = 0xFFFE;   // reaction output: leave the cell as it is
constexpr MaterialId MAT_MELT = 0xFFFD;   // reaction output: use the target's melts_to

struct MaterialProps {
    MaterialId id = MATERIAL_NONE;
    std::string name;                  // lower-case internal name (Noita style)
    Color color{255, 255, 255, 255};
    u8   color_variation = 14;         // +/- per-pixel brightness texture
    f32  glow = 0.0f;                  // 0..1 self illumination (lava, fire)

    CellType type = CellType::Solid;

    // --- general physics (Noita names) ----------------------------------
    f32 density = 1.0f;                // heavier sinks through lighter
    i32 durability = 0;                // 0..14: explosion power needed to destroy
    f32 hp = 100.0f;
    f32 stickyness = 0.0f;             // 0..1 chance per frame that a liquid does not flow sideways
    f32 slippery = 0.0f;

    // --- powder / liquid motion ------------------------------------------
    f32 liquid_gravity = 0.18f;        // acceleration, px / frame^2
    f32 slide = 1.0f;                  // powders: chance to take a diagonal step
    i32 flow_distance = 6;             // liquids: how far one pixel may flow sideways per frame
    f32 liquid_damping = 0.8f;         // splash momentum kept after impact
    bool liquid_static = false;        // never flows

    // --- gas --------------------------------------------------------------
    f32 gas_up = 0.8f;                 // chance per frame to try to rise
    f32 gas_side = 0.6f;               // horizontal jitter chance
    i32 lifetime = 0;                  // frames; 0 = infinite
    MaterialId lifetime_end_to = MATERIAL_NONE;
    f32 lifetime_end_prob = 1.0f;      // chance lifetime_end_to is used (else vanishes)

    // --- fire ------------------------------------------------------------
    bool burnable = false;
    bool on_fire = false;              // permanently burning (lava)
    i32  fire_hp = 0;                  // frames a burning pixel lasts; -1 forever
    bool requires_oxygen = true;
    f32  temperature_of_fire = 10.0f;  // ignition power of this material when burning
    f32  autoignition_temperature = 100.0f;  // lower = ignites more easily
    f32  generates_flames = 0.03f;     // chance per frame to emit a flame pixel
    f32  generates_smoke = 0.0f;       // chance per frame to emit smoke
    MaterialId on_fire_convert_to = MATERIAL_NONE;   // what is left after burning out
    f32  burnout_convert_prob = 1.0f;
    i32  flame_life = 40;              // (for the FIRE material itself)

    // --- explosives ------------------------------------------------------
    bool explosive = false;            // explodes when it burns out / is ignited
    i32  explosion_radius = 0;
    f32  explosion_power = 0.0f;

    // --- melting ---------------------------------------------------------
    MaterialId melts_to = MATERIAL_NONE;

    // --- misc ------------------------------------------------------------
    u32  tags = TAG_NONE;
    bool conductive = false;           // electrical conductivity
    f32  solid_friction = 0.3f;        // rigid bodies
    f32  solid_restitution = 0.2f;
    f32  body_density = 1.0f;          // Box2D density when this material is in a body
    bool platform = true;              // characters can stand on it

    // --- look & body interaction ------------------------------------------
    u8   texture = TEX_NONE;           // procedural surface texture
    u8   stain = STAIN_NONE;           // status stain a character gets by touching it
    u8   body_effect = FX_NONE;        // magic effect while submerged

    // --- derived, kept for the older gameplay code ----------------------
    bool movable = false;
    bool fluid = false;
    bool flammable = false;
    bool conductor = false;
    bool solid = false;

    bool is_empty() const { return type == CellType::Air; }
    bool is_mobile() const { return type == CellType::Powder || type == CellType::Liquid || type == CellType::Gas || type == CellType::Fire; }
    bool has_tag(u32 t) const { return (tags & t) != 0; }
};

struct MatSel {
    MaterialId id = 0xFFFF;   // exact material, or 0xFFFF for "use tag"
    u32 tag = 0;
    static MatSel mat(MaterialId m) { MatSel s; s.id = m; return s; }
    static MatSel by_tag(u32 t) { MatSel s; s.tag = t; return s; }
};

// A Noita-style reaction: when materials A and B are adjacent, with
// probability `prob` (per check) A becomes out_a and B becomes out_b.
struct Reaction {
    // New-style fields
    MatSel a{}, b{};
    MaterialId out_a = MAT_KEEP;
    MaterialId out_b = MAT_KEEP;
    f32 prob = 1.0f;
    bool spark = false;
    // Legacy view (filled by reaction_for) - first meaningful output
    MaterialId result = MATERIAL_NONE;
    f32 heat_release = 0.0f;
    bool consumes_both = false;
    bool creates_spark = false;
};

class MaterialSystem {
public:
    MaterialSystem();

    MaterialId register_material(MaterialProps props);
    // Case-insensitive. Also understands the legacy aliases (ROCK, METAL, POWDER ...).
    MaterialId find_by_name(const std::string& name) const;

    const MaterialProps& get(MaterialId id) const;
    const MaterialProps& operator[](MaterialId id) const { return get(id); }
    bool is_valid(MaterialId id) const;
    size_t count() const { return m_materials.size(); }
    MaterialProps& mutable_props(MaterialId id) { m_dirty = true; return m_materials[id]; }

    void add_reaction(const Reaction& r);
    // Legacy lookup, used by older code/tests: true if any rule matches (a,b).
    bool reaction_for(MaterialId a, MaterialId b, Reaction& out) const;
    const std::vector<Reaction>& reactions() const { return m_reactions; }

    // Rebuilds derived tables. Called automatically; call explicitly before the
    // simulation starts running on several threads.
    void finalize() const;
    // Indices into reactions() that apply when a cell of material `a` touches `b`
    // (a is the *first* input). Valid after finalize().
    const std::vector<u16>& rules_for(MaterialId a, MaterialId b) const;
    // True if material `a` may react with anything at all (cheap early-out).
    bool may_react(MaterialId a) const { return a < m_may_react.size() && m_may_react[a]; }

    CellFlags default_flags(MaterialId id) const;

private:
    void define_defaults();
    void define_noita_extras();
    bool matches(const MatSel& s, MaterialId id) const;

    std::vector<MaterialProps> m_materials;
    std::unordered_map<std::string, MaterialId> m_name_to_id;
    std::vector<Reaction> m_reactions;

    mutable bool m_dirty = true;
    mutable size_t m_table_n = 0;
    mutable std::vector<std::vector<u16>> m_table;   // [a * n + b]
    mutable std::vector<u8> m_may_react;
    mutable std::vector<u16> m_empty_list;
};

} // namespace vampphysics
