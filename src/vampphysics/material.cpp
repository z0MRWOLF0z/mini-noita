#include "vampphysics/material.h"
#include <algorithm>
#include <cctype>

namespace vampphysics {

static std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static void derive_legacy(MaterialProps& p) {
    p.movable   = p.type == CellType::Powder || p.type == CellType::Liquid ||
                  p.type == CellType::Gas || p.type == CellType::Fire;
    p.fluid     = p.type == CellType::Liquid || p.type == CellType::Gas || p.type == CellType::Fire;
    p.solid     = p.type == CellType::Solid;
    p.flammable = p.burnable;
    p.conductor = p.conductive;
}

MaterialSystem::MaterialSystem() {
    define_defaults();
    finalize();
}

MaterialId MaterialSystem::register_material(MaterialProps props) {
    MaterialId id = (MaterialId)m_materials.size();
    props.id = id;
    props.name = lower(props.name);
    if (props.type == CellType::Powder) props.tags |= TAG_POWDER;
    derive_legacy(props);
    m_materials.push_back(props);
    m_name_to_id[props.name] = id;
    m_dirty = true;
    return id;
}

MaterialId MaterialSystem::find_by_name(const std::string& name) const {
    auto it = m_name_to_id.find(lower(name));
    if (it == m_name_to_id.end()) return MATERIAL_NONE;
    return it->second;
}

const MaterialProps& MaterialSystem::get(MaterialId id) const {
    static const MaterialProps EMPTY = [] { MaterialProps p; p.type = CellType::Air; p.name = "void"; return p; }();
    if (id < m_materials.size()) return m_materials[id];
    return EMPTY;
}

bool MaterialSystem::is_valid(MaterialId id) const { return id < m_materials.size(); }

CellFlags MaterialSystem::default_flags(MaterialId id) const {
    if (!is_valid(id)) return FLAG_NONE;
    return m_materials[id].on_fire ? FLAG_ON_FIRE : FLAG_NONE;
}

bool MaterialSystem::matches(const MatSel& s, MaterialId id) const {
    if (s.id != 0xFFFF) return s.id == id;
    return s.tag != 0 && (get(id).tags & s.tag) != 0;
}

void MaterialSystem::add_reaction(const Reaction& r) {
    m_reactions.push_back(r);
    m_dirty = true;
}

void MaterialSystem::finalize() const {
    if (!m_dirty) return;
    const size_t n = m_materials.size();
    m_table_n = n;
    m_table.assign(n * n, {});
    m_may_react.assign(n, 0);
    for (size_t ri = 0; ri < m_reactions.size(); ++ri) {
        const Reaction& r = m_reactions[ri];
        for (size_t a = 1; a < n; ++a) {
            if (!matches(r.a, (MaterialId)a)) continue;
            for (size_t b = 1; b < n; ++b) {
                if (!matches(r.b, (MaterialId)b)) continue;
                m_table[a * n + b].push_back((u16)ri);
                m_may_react[a] = 1;
            }
        }
    }
    m_dirty = false;
}

const std::vector<u16>& MaterialSystem::rules_for(MaterialId a, MaterialId b) const {
    if (m_dirty) finalize();
    if (a >= m_table_n || b >= m_table_n) return m_empty_list;
    return m_table[(size_t)a * m_table_n + b];
}

bool MaterialSystem::reaction_for(MaterialId a, MaterialId b, Reaction& out) const {
    if (m_dirty) finalize();
    // Check both orders: reactions are symmetric from the caller's perspective.
    for (int order = 0; order < 2; ++order) {
        MaterialId x = order == 0 ? a : b, y = order == 0 ? b : a;
        for (u16 ri : rules_for(x, y)) {
            Reaction r = m_reactions[ri];
            // Legacy "result": the first output that actually produces a material.
            MaterialId res = MATERIAL_NONE;
            if (r.out_b != MAT_KEEP && r.out_b != MATERIAL_NONE) res = r.out_b;
            else if (r.out_a != MAT_KEEP && r.out_a != MATERIAL_NONE) res = r.out_a;
            if (res == MAT_MELT) res = get(y).melts_to;
            r.result = res;
            r.consumes_both = (r.out_a == MATERIAL_NONE && r.out_b == MATERIAL_NONE);
            r.creates_spark = r.spark;
            out = r;
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// The default material set. Densities and cell types follow the values listed
// on the Noita wiki's Material Information Table where available. Everything
// marked "tuned" is a best-effort approximation, kept in one place on purpose.
// ---------------------------------------------------------------------------
void MaterialSystem::define_defaults() {
    auto C = [](int r, int g, int b, int a = 255) { return Color{(u8)r, (u8)g, (u8)b, (u8)a}; };
    auto add = [&](MaterialProps p) { return register_material(std::move(p)); };

    MaterialProps p;

    // 0: air ----------------------------------------------------------------
    p = {}; p.name = "air"; p.type = CellType::Air; p.color = C(24, 26, 34); p.density = 0.0f; p.color_variation = 0;
    add(p);

    // ---- solids -----------------------------------------------------------
    p = {}; p.name = "rock"; p.type = CellType::Solid; p.color = C(92, 88, 104); p.density = 10; p.durability = 4;
    p.hp = 1000; p.tags = TAG_CORRODIBLE; p.body_density = 2.0f; p.solid_friction = 0.6f; p.color_variation = 18;
    add(p);

    p = {}; p.name = "brickwork"; p.type = CellType::Solid; p.color = C(112, 84, 66); p.density = 10; p.durability = 14;
    p.hp = 1000000; p.body_density = 2.2f;
    add(p);

    p = {}; p.name = "bedrock"; p.type = CellType::Solid; p.color = C(38, 36, 48); p.density = 10; p.durability = 14;
    p.hp = 1000000; p.color_variation = 6;
    add(p);

    p = {}; p.name = "concrete"; p.type = CellType::Solid; p.color = C(150, 150, 152); p.density = 10; p.durability = 8;
    p.hp = 30000; p.tags = TAG_CORRODIBLE; p.body_density = 2.2f;
    add(p);

    p = {}; p.name = "wood"; p.type = CellType::Solid; p.color = C(139, 94, 52); p.density = 5; p.durability = 2; p.hp = 400;
    p.burnable = true; p.fire_hp = 700; p.autoignition_temperature = 100; p.temperature_of_fire = 24;
    p.generates_flames = 0.02f; p.generates_smoke = 0.03f; p.tags = TAG_CORRODIBLE | TAG_ORGANIC | TAG_BODY;
    p.body_density = 0.6f; p.color_variation = 20;
    add(p);

    p = {}; p.name = "brick"; p.type = CellType::Solid; p.color = C(160, 82, 62); p.density = 10; p.durability = 3; p.hp = 4000;
    p.tags = TAG_CORRODIBLE | TAG_BODY; p.body_density = 1.5f;
    add(p);

    p = {}; p.name = "glass"; p.type = CellType::Solid; p.color = C(170, 210, 225, 190); p.density = 6; p.durability = 1; p.hp = 100;
    p.tags = TAG_BODY; p.body_density = 1.2f; p.color_variation = 8;
    add(p);

    p = {}; p.name = "metal"; p.type = CellType::Solid; p.color = C(160, 168, 182); p.density = 8; p.durability = 6; p.hp = 5000;
    p.conductive = true; p.tags = TAG_CORRODIBLE | TAG_METAL | TAG_BODY; p.body_density = 3.0f; p.solid_friction = 0.4f; p.color_variation = 10;
    add(p);

    p = {}; p.name = "ice"; p.type = CellType::Solid; p.color = C(170, 225, 245, 230); p.density = 6; p.durability = 1; p.hp = 100;
    p.slippery = 1.0f; p.tags = TAG_MELTABLE | TAG_BODY; p.body_density = 0.9f; p.solid_friction = 0.05f; p.color_variation = 8;
    add(p);

    p = {}; p.name = "coal"; p.type = CellType::Solid; p.color = C(30, 30, 36); p.density = 5; p.durability = 2; p.hp = 400;
    p.burnable = true; p.fire_hp = 3000; p.autoignition_temperature = 250; p.temperature_of_fire = 20;
    p.generates_flames = 0.01f; p.generates_smoke = 0.02f; p.tags = TAG_ORGANIC | TAG_BODY; p.body_density = 1.3f;
    add(p);

    // ---- powders (Noita: liquid_sand) -----------------------------------
    p = {}; p.name = "sand"; p.type = CellType::Powder; p.color = C(219, 190, 128); p.density = 6; p.hp = 800;
    p.slide = 1.0f; p.liquid_gravity = 0.20f; p.tags = TAG_CORRODIBLE;
    add(p);

    p = {}; p.name = "soil"; p.type = CellType::Powder; p.color = C(82, 58, 38); p.density = 6; p.hp = 2000;
    p.slide = 0.85f; p.liquid_gravity = 0.20f; p.tags = TAG_CORRODIBLE | TAG_ORGANIC; p.color_variation = 18;
    add(p);

    p = {}; p.name = "snow"; p.type = CellType::Powder; p.color = C(238, 244, 250); p.density = 8; p.hp = 1000;
    p.slide = 0.55f; p.liquid_gravity = 0.12f; p.tags = TAG_MELTABLE; p.color_variation = 8;
    add(p);

    p = {}; p.name = "gravel"; p.type = CellType::Powder; p.color = C(120, 116, 112); p.density = 6.5f; p.hp = 900;
    p.slide = 0.9f; p.liquid_gravity = 0.22f; p.tags = TAG_CORRODIBLE; p.color_variation = 24;
    add(p);

    p = {}; p.name = "gunpowder"; p.type = CellType::Powder; p.color = C(62, 60, 68); p.density = 7; p.hp = 1000;
    p.slide = 0.9f; p.liquid_gravity = 0.2f; p.burnable = true; p.fire_hp = 5; p.autoignition_temperature = 20;
    p.temperature_of_fire = 40; p.generates_flames = 0.5f; p.explosive = true; p.explosion_radius = 5; p.explosion_power = 3.0f;
    p.tags = TAG_EXPLOSIVE | TAG_CORRODIBLE;
    add(p);

    p = {}; p.name = "gold"; p.type = CellType::Powder; p.color = C(240, 200, 70); p.density = 9; p.hp = 8000;
    p.slide = 0.9f; p.conductive = true; p.color_variation = 20;
    add(p);

    // ---- liquids -------------------------------------------------------------
    p = {}; p.name = "water"; p.type = CellType::Liquid; p.color = C(46, 100, 180, 215); p.density = 4.0f; p.flow_distance = 9;
    p.conductive = true; p.tags = TAG_EXTINGUISH | TAG_WATER; p.color_variation = 10;
    add(p);

    p = {}; p.name = "oil"; p.type = CellType::Liquid; p.color = C(84, 58, 34, 225); p.density = 1.0f; p.flow_distance = 6;
    p.stickyness = 0.22f; p.burnable = true; p.fire_hp = 70; p.autoignition_temperature = 12; p.temperature_of_fire = 14;
    p.generates_flames = 0.12f; p.generates_smoke = 0.04f; p.color_variation = 8;
    add(p);

    p = {}; p.name = "acid"; p.type = CellType::Liquid; p.color = C(110, 235, 60, 225); p.density = 2.9f; p.flow_distance = 7;
    p.conductive = true; p.tags = TAG_ACID; p.color_variation = 14; p.glow = 0.25f;
    add(p);

    p = {}; p.name = "lava"; p.type = CellType::Liquid; p.color = C(255, 96, 16); p.density = 6.0f; p.flow_distance = 3;
    p.stickyness = 0.6f; p.on_fire = true; p.burnable = false; p.fire_hp = -1; p.temperature_of_fire = 120;
    p.generates_flames = 0.004f; p.generates_smoke = 0.002f; p.tags = TAG_HEAT; p.glow = 1.0f; p.color_variation = 24;
    add(p);

    p = {}; p.name = "blood"; p.type = CellType::Liquid; p.color = C(140, 10, 12, 235); p.density = 4.1f; p.flow_distance = 6;
    p.stickyness = 0.18f; p.conductive = true; p.tags = TAG_EXTINGUISH | TAG_ORGANIC; p.color_variation = 8;
    add(p);

    p = {}; p.name = "sludge"; p.type = CellType::Liquid; p.color = C(96, 160, 70, 225); p.density = 3.0f; p.flow_distance = 4;
    p.stickyness = 0.45f; p.conductive = true; p.tags = TAG_EXTINGUISH;
    add(p);

    p = {}; p.name = "alcohol"; p.type = CellType::Liquid; p.color = C(200, 215, 175, 170); p.density = 3.0f; p.flow_distance = 9;
    p.burnable = true; p.fire_hp = 25; p.autoignition_temperature = 8; p.temperature_of_fire = 14;
    p.generates_flames = 0.2f; p.color_variation = 6;
    add(p);

    // Noita's "freezing liquid": turns water to ice and lava to rock on contact
    p = {}; p.name = "cryo"; p.type = CellType::Liquid; p.color = C(120, 200, 255, 220); p.density = 3.6f; p.flow_distance = 8;
    p.color_variation = 14; p.glow = 0.15f; p.tags = TAG_EXTINGUISH;
    add(p);

    p = {}; p.name = "molten_metal"; p.type = CellType::Liquid; p.color = C(236, 186, 150); p.density = 5.0f; p.flow_distance = 3;
    p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 90; p.tags = TAG_HEAT; p.glow = 0.9f;
    p.generates_flames = 0.002f; p.conductive = true;
    add(p);

    // ---- gases --------------------------------------------------------------
    p = {}; p.name = "steam"; p.type = CellType::Gas; p.color = C(210, 215, 228, 120); p.density = 1.0f;
    p.lifetime = 700; p.gas_up = 0.55f; p.gas_side = 0.7f; p.color_variation = 6;
    p.lifetime_end_prob = 0.75f;           // condenses back to water (set below), otherwise vanishes
    add(p);

    p = {}; p.name = "smoke"; p.type = CellType::Gas; p.color = C(70, 70, 78, 150); p.density = 1.0f;
    p.lifetime = 350; p.gas_up = 0.65f; p.gas_side = 0.6f;
    add(p);

    p = {}; p.name = "methane"; p.type = CellType::Gas; p.color = C(150, 190, 120, 70); p.density = 0.8f;
    p.lifetime = 0; p.gas_up = 0.6f; p.gas_side = 0.8f; p.burnable = true; p.fire_hp = 6; p.autoignition_temperature = 6;
    p.temperature_of_fire = 30; p.generates_flames = 0.7f; p.requires_oxygen = false;
    add(p);

    // ---- fire (the flame pixel itself) --------------------------------------
    p = {}; p.name = "fire"; p.type = CellType::Fire; p.color = C(255, 150, 30, 235); p.density = 0.5f;
    p.tags = TAG_HEAT; p.temperature_of_fire = 30; p.flame_life = 40; p.glow = 1.0f; p.color_variation = 40;
    add(p);

    // Resolve forward references now that every id exists.
    MaterialId water = find_by_name("water"), steam = find_by_name("steam"), smoke = find_by_name("smoke");
    MaterialId lava = find_by_name("lava"), rock = find_by_name("rock"), fire = find_by_name("fire");
    MaterialId lava_id = lava; (void)lava_id;
    m_materials[steam].lifetime_end_to = water;
    m_materials[find_by_name("snow")].melts_to = water;
    m_materials[find_by_name("ice")].melts_to = water;
    m_materials[find_by_name("wood")].on_fire_convert_to = MATERIAL_NONE;
    m_materials[find_by_name("coal")].on_fire_convert_to = MATERIAL_NONE;
    (void)smoke; (void)fire;

    // Legacy aliases used by the older gameplay code and tests.
    m_name_to_id["powder"] = find_by_name("gunpowder");

    // ---- reactions -----------------------------------------------------------
    auto R = [&](MatSel a, MatSel b, MaterialId oa, MaterialId ob, f32 prob, bool spark = false) {
        Reaction r; r.a = a; r.b = b; r.out_a = oa; r.out_b = ob; r.prob = prob; r.spark = spark;
        add_reaction(r);
    };
    auto M = [&](const char* n) { return MatSel::mat(find_by_name(n)); };
    auto T = [&](u32 t) { return MatSel::by_tag(t); };

    // flames die on contact with water-like liquids, which flash into steam
    R(M("fire"), T(TAG_EXTINGUISH), MATERIAL_NONE, steam, 0.6f, true);
    // lava meets water: the lava cools to stone, the water flashes to steam
    R(M("lava"), M("water"), rock, steam, 0.35f, true);
    // heat melts anything meltable (snow, ice)
    R(T(TAG_HEAT), T(TAG_MELTABLE), MAT_KEEP, MAT_MELT, 0.08f);
    R(M("lava"), T(TAG_MELTABLE), MAT_KEEP, MAT_MELT, 0.5f);
    // lava melts sand / soil / gravel into more lava (Noita: "sand melts to lava")
    R(M("lava"), M("sand"), MAT_KEEP, lava, 0.10f);
    R(M("lava"), M("soil"), MAT_KEEP, lava, 0.10f);
    R(M("lava"), M("gravel"), MAT_KEEP, lava, 0.06f);
    // acid eats corrodible things. Acid is slowly used up in the process.
    R(T(TAG_ACID), T(TAG_CORRODIBLE), MAT_KEEP, MATERIAL_NONE, 0.045f);
    R(T(TAG_ACID), T(TAG_CORRODIBLE), MATERIAL_NONE, MATERIAL_NONE, 0.012f);
    // freezing liquid: freezes water (becoming ice itself), cools lava, sets blood
    R(M("cryo"), M("water"), MAT_KEEP, find_by_name("ice"), 0.25f);
    R(M("cryo"), M("lava"), MAT_KEEP, rock, 0.5f);
    R(M("cryo"), M("blood"), MAT_KEEP, find_by_name("ice"), 0.25f);
    // acid and water dilute: acid pixel becomes water now and then
    R(M("acid"), M("water"), water, MAT_KEEP, 0.004f);

    define_noita_extras();
}


// ---------------------------------------------------------------------------
// Noita material set, part two: ~70 more materials with the names, cell types and
// densities listed on the Noita wiki (oil 1.0 < acid 2.9 < sludge/freezing liquid 3.0
// < water 4.0 < blood 4.1 < slime 5.0 < lava 6.0 < void liquid 14.5), the stain /
// body-effect rules, surface textures and the alchemy reactions between them.
// Colours are original approximations - Noita's art is proprietary.
// ---------------------------------------------------------------------------
void MaterialSystem::define_noita_extras() {
    auto C = [](int r, int g, int b, int a = 255) { return Color{(u8)r, (u8)g, (u8)b, (u8)a}; };
    auto with = [&](const char* n, auto&& fn) { MaterialProps& m = m_materials[find_by_name(n)]; fn(m); };
    auto mk = [&](const char* name, CellType t, Color col, f32 density, auto&& fn) {
        MaterialProps p; p.name = name; p.type = t; p.color = col; p.density = density; fn(p); register_material(std::move(p));
    };
    const CellType S = CellType::Solid, P = CellType::Powder, L = CellType::Liquid, G = CellType::Gas;

    // ---- textures, stains and real densities for the materials defined above ----
    with("rock", [](MaterialProps& m) { m.texture = TEX_ROCK; });
    with("bedrock", [](MaterialProps& m) { m.texture = TEX_ROCK; });
    with("concrete", [](MaterialProps& m) { m.texture = TEX_ROCK; m.tags |= TAG_CORRODIBLE; });
    with("brickwork", [](MaterialProps& m) { m.texture = TEX_BRICK; });
    with("brick", [](MaterialProps& m) { m.texture = TEX_BRICK; });
    with("wood", [](MaterialProps& m) { m.texture = TEX_WOOD; });
    with("metal", [](MaterialProps& m) { m.texture = TEX_METAL; m.tags |= TAG_CORRODIBLE; });
    with("glass", [](MaterialProps& m) { m.texture = TEX_CRYSTAL; });
    with("ice", [](MaterialProps& m) { m.texture = TEX_ICE; });
    with("coal", [](MaterialProps& m) { m.texture = TEX_EMBER; });
    with("sand", [](MaterialProps& m) { m.texture = TEX_GRAIN; });
    with("soil", [](MaterialProps& m) { m.texture = TEX_GRAIN; });
    with("snow", [](MaterialProps& m) { m.texture = TEX_SNOW; });
    with("gravel", [](MaterialProps& m) { m.texture = TEX_ROCK; });
    with("gold", [](MaterialProps& m) { m.texture = TEX_SPARKLE; });
    with("water", [](MaterialProps& m) { m.texture = TEX_WATER; m.stain = STAIN_WET; });
    with("oil", [](MaterialProps& m) { m.texture = TEX_WATER; m.stain = STAIN_OIL; m.tags |= TAG_IMPURE; });
    with("acid", [](MaterialProps& m) { m.texture = TEX_BUBBLE; m.stain = STAIN_TOXIC; m.tags |= TAG_IMPURE; });
    with("lava", [](MaterialProps& m) { m.texture = TEX_LAVA; });
    with("blood", [](MaterialProps& m) { m.texture = TEX_WATER; m.stain = STAIN_BLOOD; m.tags |= TAG_BLOOD | TAG_IMPURE; });
    with("sludge", [](MaterialProps& m) { m.texture = TEX_BUBBLE; m.stain = STAIN_TOXIC; m.tags |= TAG_POISON | TAG_IMPURE; });
    with("alcohol", [](MaterialProps& m) { m.texture = TEX_WATER; m.tags |= TAG_IMPURE; });
    with("cryo", [](MaterialProps& m) { m.texture = TEX_ICE; m.density = 3.0f; });   // wiki: freezing liquid 3.0
    with("molten_metal", [](MaterialProps& m) { m.texture = TEX_LAVA; });

    // ---- more solids -----------------------------------------------------------------
    mk("dense_rock", S, C(104, 88, 74), 10, [](MaterialProps& p) { p.durability = 10; p.hp = 100000; p.texture = TEX_ROCK; p.body_density = 2.4f; });
    mk("cursed_rock", S, C(70, 48, 78), 10, [](MaterialProps& p) { p.durability = 14; p.hp = 1000000; p.texture = TEX_ROCK; p.glow = 0.12f; });
    mk("frozen_rock", S, C(150, 172, 196), 10, [](MaterialProps& p) { p.durability = 4; p.hp = 1000; p.texture = TEX_ICE; p.tags = TAG_CORRODIBLE; });
    mk("volcanic_rock", S, C(92, 38, 34), 10, [](MaterialProps& p) { p.durability = 3; p.hp = 1000; p.texture = TEX_ROCK; p.glow = 0.05f; });
    mk("damp_rock", S, C(74, 86, 112), 10, [](MaterialProps& p) { p.durability = 4; p.hp = 1000; p.texture = TEX_ROCK; p.tags = TAG_CORRODIBLE; });
    mk("toxic_rock", S, C(92, 120, 76), 10, [](MaterialProps& p) { p.durability = 4; p.hp = 1000; p.texture = TEX_ROCK; p.glow = 0.1f; p.stain = STAIN_TOXIC; p.tags = TAG_CORRODIBLE; });
    mk("vault_rock", S, C(66, 82, 76), 10, [](MaterialProps& p) { p.durability = 4; p.hp = 100000; p.texture = TEX_BRICK; });
    mk("granite_ground", S, C(118, 112, 110), 8, [](MaterialProps& p) { p.durability = 4; p.hp = 20000; p.texture = TEX_ROCK; p.tags = TAG_CORRODIBLE; });
    mk("lush_ground", S, C(70, 96, 52), 8, [](MaterialProps& p) { p.durability = 4; p.hp = 20000; p.texture = TEX_MOSS; p.tags = TAG_CORRODIBLE; });
    mk("fungal_soil", S, C(96, 68, 104), 8, [](MaterialProps& p) { p.durability = 4; p.hp = 20000; p.texture = TEX_MOSS; p.glow = 0.08f; p.tags = TAG_CORRODIBLE; });
    mk("coal_vein", S, C(34, 32, 40), 8, [](MaterialProps& p) { p.durability = 8; p.hp = 25000; p.texture = TEX_EMBER; p.burnable = true; p.fire_hp = 400; p.autoignition_temperature = 40; p.generates_flames = 0.01f; p.tags = TAG_CORRODIBLE; });
    mk("gold_vein", S, C(214, 170, 60), 8, [](MaterialProps& p) { p.durability = 4; p.hp = 20000; p.texture = TEX_SPARKLE; p.conductive = true; p.tags = TAG_CORRODIBLE | TAG_METAL; });
    mk("steel", S, C(150, 158, 172), 10, [](MaterialProps& p) { p.durability = 12; p.hp = 100000; p.texture = TEX_METAL; p.conductive = true; p.tags = TAG_METAL | TAG_CORRODIBLE; p.body_density = 4.0f; });
    mk("dense_steel", S, C(118, 126, 142), 10, [](MaterialProps& p) { p.durability = 13; p.hp = 300000; p.texture = TEX_METAL; p.conductive = true; p.tags = TAG_METAL; });
    mk("rusted_steel", S, C(138, 92, 62), 10, [](MaterialProps& p) { p.durability = 11; p.hp = 30000; p.texture = TEX_METAL; p.conductive = true; p.tags = TAG_METAL | TAG_CORRODIBLE; });
    mk("tempered_glass", S, C(180, 214, 230, 170), 6, [](MaterialProps& p) { p.durability = 8; p.hp = 5000; p.texture = TEX_CRYSTAL; });
    mk("temple_brick_mossy", S, C(98, 106, 72), 10, [](MaterialProps& p) { p.durability = 14; p.hp = 1000000; p.texture = TEX_BRICK; });
    mk("wax", S, C(226, 208, 150), 5, [](MaterialProps& p) { p.durability = 2; p.hp = 400; p.burnable = true; p.fire_hp = 160; p.autoignition_temperature = 30; p.generates_flames = 0.04f; p.texture = TEX_GRAIN; });
    mk("cheese", S, C(236, 190, 60), 5, [](MaterialProps& p) { p.durability = 5; p.hp = 600; p.texture = TEX_BUBBLE; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk("meat", S, C(190, 76, 86), 5, [](MaterialProps& p) { p.durability = 2; p.hp = 300; p.texture = TEX_FLESH; p.burnable = true; p.fire_hp = 120; p.autoignition_temperature = 60; p.generates_smoke = 0.03f; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk("bone_wall", S, C(222, 214, 190), 6, [](MaterialProps& p) { p.durability = 3; p.hp = 1200; p.texture = TEX_GRAIN; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk("cloth", S, C(160, 126, 100), 4, [](MaterialProps& p) { p.durability = 1; p.hp = 100; p.texture = TEX_FLESH; p.burnable = true; p.fire_hp = 90; p.autoignition_temperature = 16; p.generates_flames = 0.1f; });
    mk("cactus", S, C(70, 140, 80), 4, [](MaterialProps& p) { p.durability = 2; p.hp = 300; p.texture = TEX_MOSS; p.burnable = true; p.fire_hp = 100; p.autoignition_temperature = 50; p.tags = TAG_ORGANIC; });
    mk("crystal_blue", S, C(120, 190, 250, 235), 6, [](MaterialProps& p) { p.durability = 6; p.hp = 2000; p.texture = TEX_CRYSTAL; p.glow = 0.45f; p.color_variation = 30; });
    mk("magic_crystal", S, C(190, 120, 250, 235), 6, [](MaterialProps& p) { p.durability = 6; p.hp = 2000; p.texture = TEX_CRYSTAL; p.glow = 0.7f; p.color_variation = 30; p.tags = TAG_MAGIC; });
    mk("glowing_stone", S, C(180, 240, 120), 8, [](MaterialProps& p) { p.durability = 4; p.hp = 5000; p.texture = TEX_CRYSTAL; p.glow = 0.9f; });
    mk("gem_blue", S, C(60, 120, 255, 240), 8, [](MaterialProps& p) { p.durability = 5; p.hp = 3000; p.texture = TEX_CRYSTAL; p.glow = 0.5f; });
    mk("gem_red", S, C(255, 60, 90, 240), 8, [](MaterialProps& p) { p.durability = 5; p.hp = 3000; p.texture = TEX_CRYSTAL; p.glow = 0.5f; });
    mk("gem_green", S, C(60, 230, 130, 240), 8, [](MaterialProps& p) { p.durability = 5; p.hp = 3000; p.texture = TEX_CRYSTAL; p.glow = 0.5f; });

    // ---- more powders ------------------------------------------------------------------
    mk("salt", P, C(236, 226, 228), 6, [](MaterialProps& p) { p.hp = 800; p.texture = TEX_SNOW; });
    mk("bone_dust", P, C(214, 206, 184), 6, [](MaterialProps& p) { p.hp = 800; p.texture = TEX_GRAIN; p.tags |= TAG_ORGANIC; });
    mk("brass", P, C(208, 170, 80), 9, [](MaterialProps& p) { p.hp = 6000; p.texture = TEX_SPARKLE; p.conductive = true; });
    mk("copper", P, C(210, 120, 70), 9, [](MaterialProps& p) { p.hp = 6000; p.texture = TEX_SPARKLE; p.conductive = true; });
    mk("rust", P, C(150, 86, 52), 8, [](MaterialProps& p) { p.hp = 3000; p.texture = TEX_GRAIN; });
    mk("sulphur", P, C(232, 218, 70), 6, [](MaterialProps& p) { p.hp = 800; p.texture = TEX_GRAIN; p.burnable = true; p.fire_hp = 60; p.autoignition_temperature = 20; p.temperature_of_fire = 20; p.generates_flames = 0.1f; p.generates_smoke = 0.05f; });
    mk("fungi", P, C(110, 190, 90), 5, [](MaterialProps& p) { p.hp = 500; p.texture = TEX_MOSS; p.glow = 0.12f; p.burnable = true; p.fire_hp = 40; p.autoignition_temperature = 30; p.tags |= TAG_ORGANIC; });
    mk("moss", P, C(76, 130, 62), 5, [](MaterialProps& p) { p.hp = 500; p.texture = TEX_MOSS; p.burnable = true; p.fire_hp = 50; p.autoignition_temperature = 36; p.tags |= TAG_ORGANIC; });
    mk("blue_sand", P, C(110, 160, 230), 6, [](MaterialProps& p) { p.hp = 800; p.texture = TEX_GRAIN; p.glow = 0.08f; });
    mk("purifying_powder", P, C(206, 232, 255), 6, [](MaterialProps& p) { p.hp = 600; p.texture = TEX_SNOW; p.glow = 0.12f; p.tags |= TAG_MAGIC; });
    mk("burning_powder", P, C(236, 110, 40), 7, [](MaterialProps& p) { p.hp = 800; p.on_fire = true; p.fire_hp = -1; p.glow = 0.7f; p.temperature_of_fire = 40; p.generates_flames = 0.05f; p.tags |= TAG_HEAT; p.texture = TEX_EMBER; });
    mk("gunpowder_explosive", P, C(196, 88, 108), 7, [](MaterialProps& p) { p.hp = 1000; p.burnable = true; p.fire_hp = 3; p.autoignition_temperature = 8; p.temperature_of_fire = 40; p.generates_flames = 0.5f;
        p.explosive = true; p.explosion_radius = 12; p.explosion_power = 2.2f; p.tags |= TAG_EXPLOSIVE; p.texture = TEX_GRAIN; });

    // ---- more liquids (density = wiki value) ----------------------------------------------
    mk("slime", L, C(120, 196, 108, 225), 5.0f, [](MaterialProps& p) { p.flow_distance = 2; p.stickyness = 0.7f; p.tags = TAG_EXTINGUISH | TAG_SLIME | TAG_IMPURE; p.stain = STAIN_SLIME; p.texture = TEX_BUBBLE; p.glow = 0.45f; p.color_variation = 16; });
    mk("poison", L, C(150, 210, 60, 225), 3.0f, [](MaterialProps& p) { p.flow_distance = 6; p.tags = TAG_POISON | TAG_IMPURE; p.stain = STAIN_TOXIC; p.texture = TEX_BUBBLE; p.glow = 0.2f; });
    mk("brine", L, C(74, 130, 150, 215), 4.1f, [](MaterialProps& p) { p.flow_distance = 8; p.conductive = true; p.tags = TAG_EXTINGUISH | TAG_WATER; p.stain = STAIN_WET; p.texture = TEX_WATER; });
    mk("swamp", L, C(76, 98, 52, 225), 4.0f, [](MaterialProps& p) { p.flow_distance = 5; p.stickyness = 0.3f; p.tags = TAG_EXTINGUISH | TAG_WATER | TAG_IMPURE; p.stain = STAIN_WET; p.texture = TEX_BUBBLE; });
    mk("urine", L, C(224, 206, 70, 205), 4.0f, [](MaterialProps& p) { p.flow_distance = 8; p.conductive = true; p.tags = TAG_EXTINGUISH | TAG_IMPURE; p.stain = STAIN_WET; p.texture = TEX_WATER; });
    mk("vomit", L, C(176, 168, 90, 225), 1.0f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.tags = TAG_IMPURE; p.texture = TEX_BUBBLE; });
    mk("worm_blood", L, C(196, 92, 160, 230), 2.123f, [](MaterialProps& p) { p.flow_distance = 5; p.stickyness = 0.2f; p.tags = TAG_ORGANIC | TAG_IMPURE; p.stain = STAIN_BLOOD; p.texture = TEX_WATER; });
    mk("cement", L, C(150, 150, 146, 240), 5.0f, [](MaterialProps& p) { p.flow_distance = 2; p.stickyness = 0.85f; p.texture = TEX_GRAIN; });
    mk("liquid_fire", L, C(255, 130, 40, 230), 1.0f, [](MaterialProps& p) { p.flow_distance = 6; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 60; p.generates_flames = 0.05f; p.generates_smoke = 0.01f; p.glow = 0.9f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk("juhannussima", L, C(236, 200, 120, 205), 3.5f, [](MaterialProps& p) { p.flow_distance = 8; p.tags = TAG_EXTINGUISH | TAG_WATER | TAG_IMPURE; p.stain = STAIN_WET; p.texture = TEX_WATER; });
    mk("molten_gold", L, C(255, 214, 80), 5.0f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 80; p.glow = 0.9f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk("molten_glass", L, C(255, 170, 90), 5.0f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 70; p.glow = 0.8f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    // magical liquids ("alchemy"): mostly flask-only, each with a body effect
    auto magic = [&](const char* n, Color c, f32 d, u8 fx, f32 glow) {
        mk(n, L, c, d, [&](MaterialProps& p) { p.flow_distance = 7; p.tags = TAG_MAGIC | TAG_IMPURE; p.body_effect = fx; p.glow = glow; p.texture = TEX_BUBBLE; p.stain = STAIN_NONE; });
    };
    magic("healthium", C(250, 120, 200, 215), 4.0f, FX_HEAL, 0.5f);
    magic("teleportatium", C(80, 130, 255, 215), 4.21f, FX_TELEPORT, 0.6f);
    magic("unstable_teleportatium", C(110, 150, 255, 215), 4.43f, FX_TELEPORT, 0.8f);
    magic("acceleratium", C(255, 170, 60, 215), 4.0f, FX_SPEED, 0.5f);
    magic("levitatium", C(160, 240, 255, 215), 4.0f, FX_LEVITATE, 0.5f);
    magic("polymorphine", C(240, 120, 240, 215), 4.14f, FX_NONE, 0.6f);
    magic("berserkium", C(230, 60, 60, 215), 2.412f, FX_NONE, 0.5f);
    magic("midas", C(255, 220, 100, 215), 4.0f, FX_NONE, 0.7f);
    magic("pheromone", C(240, 160, 190, 215), 4.76f, FX_NONE, 0.3f);
    magic("concentrated_mana", C(90, 170, 255, 215), 4.921f, FX_NONE, 0.9f);
    magic("void_liquid", C(28, 12, 44, 240), 14.5f, FX_NONE, 0.0f);

    // ---- more gases -----------------------------------------------------------------------
    mk("toxic_gas", G, C(120, 200, 80, 110), 0.9f, [](MaterialProps& p) { p.lifetime = 500; p.gas_up = 0.5f; p.gas_side = 0.8f; p.tags = TAG_POISON; p.stain = STAIN_TOXIC; p.glow = 0.15f; });
    mk("alcohol_gas", G, C(206, 220, 180, 80), 0.8f, [](MaterialProps& p) { p.lifetime = 400; p.gas_up = 0.6f; p.gas_side = 0.8f; p.burnable = true; p.fire_hp = 5; p.autoignition_temperature = 6; p.temperature_of_fire = 24; p.generates_flames = 0.5f; p.requires_oxygen = false; });
    mk("blood_mist", G, C(170, 20, 30, 120), 1.0f, [](MaterialProps& p) { p.lifetime = 140; p.gas_up = 0.2f; p.gas_side = 0.9f; p.stain = STAIN_BLOOD; });
    mk("slime_mist", G, C(130, 210, 110, 120), 1.0f, [](MaterialProps& p) { p.lifetime = 160; p.gas_up = 0.2f; p.gas_side = 0.9f; p.stain = STAIN_SLIME; });
    mk("poison_mist", G, C(160, 220, 70, 120), 1.0f, [](MaterialProps& p) { p.lifetime = 160; p.gas_up = 0.2f; p.gas_side = 0.9f; p.tags = TAG_POISON; p.stain = STAIN_TOXIC; });
    m_name_to_id["flammable_gas"] = find_by_name("methane");

    // ---- alchemy / reactions (probabilities scaled from the wiki "reaction rate") -----------
    auto R = [&](MatSel a, MatSel b, MaterialId oa, MaterialId ob, f32 prob) {
        Reaction r; r.a = a; r.b = b; r.out_a = oa; r.out_b = ob; r.prob = prob; add_reaction(r);
    };
    auto M = [&](const char* n) { return MatSel::mat(find_by_name(n)); };
    auto T = [&](u32 t) { return MatSel::by_tag(t); };
    auto id = [&](const char* n) { return find_by_name(n); };
    // slime puts fires out far more reliably than water, and pairs with poison + blood
    R(M("fire"), M("slime"), MATERIAL_NONE, MAT_KEEP, 0.9f);
    R(M("poison"), M("blood"), id("slime"), id("slime"), 0.15f);
    R(M("slime"), M("water"), MAT_KEEP, id("slime_mist"), 0.02f);
    // lava + blood -> volcanic rock (wiki), frozen things melt
    R(M("lava"), M("blood"), id("volcanic_rock"), id("steam"), 0.35f);
    R(M("lava"), M("steel"), MAT_KEEP, id("molten_metal"), 0.02f);
    R(M("lava"), M("rock"), MAT_KEEP, id("lava"), 0.003f);              // rock slowly melts back into lava
    R(M("lava"), M("volcanic_rock"), MAT_KEEP, id("lava"), 0.01f);
    // steel rusts in water
    R(M("steel"), M("water"), id("rusted_steel"), MAT_KEEP, 0.004f);
    // acid dissolves what is tagged corrodible (already generic); dense rock/glass/bedrock resist
    // teleportatium + copper -> brass + smoke (wiki: rate 50)
    R(M("teleportatium"), M("copper"), id("smoke"), id("brass"), 0.25f);
    // draught of midas turns powders into gold
    R(M("midas"), T(TAG_POWDER), MAT_KEEP, id("gold"), 0.3f);
    // purifying powder cleans impure liquids into water
    R(M("purifying_powder"), T(TAG_IMPURE), MAT_KEEP, id("water"), 0.4f);
    // damp rock sweats, freezing liquid freezes everything wet
    R(M("cryo"), M("slime"), MAT_KEEP, id("ice"), 0.15f);
    R(M("cryo"), M("blood"), MAT_KEEP, id("ice"), 0.2f);
    // whiskey fumes / methane burn through the generic burnable path; explosive powder is flagged above
    // water puts out burning oil only by mixing; steam flashes when molten things meet water
    R(M("molten_metal"), M("water"), id("steel"), id("steam"), 0.25f);
    R(M("molten_gold"), M("water"), id("gold"), id("steam"), 0.25f);
    R(M("molten_glass"), M("water"), id("glass"), id("steam"), 0.25f);
    // lava makes sand into molten glass sometimes
    R(M("lava"), M("salt"), MAT_KEEP, id("steam"), 0.1f);

    // ======================= part three: the rest of the roster =======================
    // (skips any name that already exists, so custom material sets can override these)
    auto mk3 = [&](const char* name, CellType t, Color col, f32 density, auto&& fn) {
        if (find_by_name(name) != MATERIAL_NONE) return;
        mk(name, t, col, density, fn);
    };
    // -- solids
    mk3("wood_tree", S, C(104, 74, 46), 5, [](MaterialProps& p) { p.durability = 2; p.hp = 400; p.texture = TEX_WOOD; p.burnable = true; p.fire_hp = 400; p.autoignition_temperature = 26; p.generates_flames = 0.03f; p.generates_smoke = 0.01f; p.tags = TAG_CORRODIBLE | TAG_ORGANIC; });
    mk3("wood_wall", S, C(120, 86, 54), 6, [](MaterialProps& p) { p.durability = 3; p.hp = 600; p.texture = TEX_WOOD; p.burnable = true; p.fire_hp = 500; p.autoignition_temperature = 26; p.generates_flames = 0.03f; p.tags = TAG_CORRODIBLE | TAG_ORGANIC; });
    mk3("wood_burns_forever", S, C(150, 90, 50), 6, [](MaterialProps& p) { p.durability = 3; p.hp = 600; p.texture = TEX_WOOD; p.burnable = true; p.fire_hp = 100000; p.autoignition_temperature = 12; p.generates_flames = 0.2f; p.generates_smoke = 0.05f; p.glow = 0.3f; });
    mk3("templebrick_golden", S, C(214, 176, 78), 10, [](MaterialProps& p) { p.durability = 14; p.hp = 1000000; p.texture = TEX_BRICK; p.glow = 0.12f; });
    mk3("templebrick_diamond", S, C(150, 210, 230), 10, [](MaterialProps& p) { p.durability = 14; p.hp = 1000000; p.texture = TEX_CRYSTAL; p.glow = 0.2f; });
    mk3("silver_vein", S, C(196, 204, 216), 8, [](MaterialProps& p) { p.durability = 4; p.hp = 20000; p.texture = TEX_SPARKLE; p.conductive = true; p.tags = TAG_CORRODIBLE | TAG_METAL; });
    mk3("copper_vein", S, C(200, 118, 72), 8, [](MaterialProps& p) { p.durability = 4; p.hp = 20000; p.texture = TEX_SPARKLE; p.conductive = true; p.tags = TAG_CORRODIBLE | TAG_METAL; });
    mk3("fuse", S, C(170, 150, 96), 3, [](MaterialProps& p) { p.durability = 1; p.hp = 40; p.texture = TEX_GRAIN; p.burnable = true; p.fire_hp = 6; p.autoignition_temperature = 4; p.generates_flames = 0.3f; });
    mk3("tnt", S, C(206, 62, 62), 6, [](MaterialProps& p) { p.durability = 2; p.hp = 200; p.texture = TEX_BRICK; p.burnable = true; p.fire_hp = 3; p.autoignition_temperature = 6; p.explosive = true; p.explosion_radius = 22; p.explosion_power = 5.0f; p.tags = TAG_EXPLOSIVE | TAG_CORRODIBLE; });
    mk3("meteorite", S, C(60, 40, 52), 10, [](MaterialProps& p) { p.durability = 9; p.hp = 80000; p.texture = TEX_ROCK; p.glow = 0.55f; });
    mk3("vine", S, C(60, 132, 60), 3, [](MaterialProps& p) { p.durability = 1; p.hp = 60; p.texture = TEX_MOSS; p.burnable = true; p.fire_hp = 60; p.autoignition_temperature = 20; p.generates_flames = 0.06f; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk3("root", S, C(110, 80, 52), 4, [](MaterialProps& p) { p.durability = 2; p.hp = 150; p.texture = TEX_WOOD; p.burnable = true; p.fire_hp = 120; p.autoignition_temperature = 30; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk3("grass", S, C(84, 160, 70), 3, [](MaterialProps& p) { p.durability = 1; p.hp = 40; p.texture = TEX_MOSS; p.burnable = true; p.fire_hp = 30; p.autoignition_temperature = 14; p.generates_flames = 0.1f; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk3("grass_holy", S, C(180, 240, 170), 3, [](MaterialProps& p) { p.durability = 1; p.hp = 40; p.texture = TEX_MOSS; p.glow = 0.5f; p.tags = TAG_ORGANIC; });
    mk3("mushroom_wall", S, C(196, 120, 150), 4, [](MaterialProps& p) { p.durability = 2; p.hp = 200; p.texture = TEX_FLESH; p.glow = 0.2f; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk3("snowrock", S, C(190, 204, 224), 9, [](MaterialProps& p) { p.durability = 4; p.hp = 20000; p.texture = TEX_SNOW; p.tags = TAG_CORRODIBLE; });
    mk3("sandstone", S, C(196, 168, 118), 8, [](MaterialProps& p) { p.durability = 3; p.hp = 1500; p.texture = TEX_GRAIN; p.tags = TAG_CORRODIBLE; });
    mk3("marble", S, C(220, 218, 226), 9, [](MaterialProps& p) { p.durability = 6; p.hp = 30000; p.texture = TEX_CRYSTAL; });
    mk3("obsidian", S, C(30, 24, 44), 10, [](MaterialProps& p) { p.durability = 7; p.hp = 60000; p.texture = TEX_CRYSTAL; p.glow = 0.08f; });
    mk3("basalt", S, C(70, 72, 82), 10, [](MaterialProps& p) { p.durability = 5; p.hp = 20000; p.texture = TEX_ROCK; p.tags = TAG_CORRODIBLE; });
    mk3("rock_loose", S, C(130, 120, 112), 8, [](MaterialProps& p) { p.durability = 1; p.hp = 100; p.texture = TEX_ROCK; p.tags = TAG_CORRODIBLE; });
    // -- powders
    mk3("mud", P, C(98, 72, 52), 6, [](MaterialProps& p) { p.hp = 900; p.texture = TEX_GRAIN; p.stickyness = 0.7f; p.tags |= TAG_CORRODIBLE; });
    mk3("snow_sticky", P, C(214, 226, 240), 4, [](MaterialProps& p) { p.hp = 600; p.texture = TEX_SNOW; p.stickyness = 0.8f; p.tags |= TAG_MELTABLE; });
    mk3("gunpowder_unstable_big", P, C(214, 90, 120), 7, [](MaterialProps& p) { p.hp = 1000; p.burnable = true; p.fire_hp = 3; p.autoignition_temperature = 8; p.explosive = true; p.explosion_radius = 22; p.explosion_power = 4.5f; p.tags |= TAG_EXPLOSIVE; p.texture = TEX_GRAIN; });
    mk3("fungi_yellow", P, C(226, 206, 80), 5, [](MaterialProps& p) { p.hp = 500; p.texture = TEX_MOSS; p.glow = 0.2f; p.burnable = true; p.fire_hp = 40; p.autoignition_temperature = 30; p.tags |= TAG_ORGANIC; });
    mk3("plastic_red", P, C(220, 60, 64), 6, [](MaterialProps& p) { p.hp = 1500; p.texture = TEX_GRAIN; p.burnable = true; p.fire_hp = 90; p.autoignition_temperature = 30; p.generates_smoke = 0.1f; });
    mk3("sodium", P, C(214, 214, 226), 5, [](MaterialProps& p) { p.hp = 600; p.texture = TEX_SPARKLE; p.conductive = true; });
    mk3("silver", P, C(206, 212, 222), 9, [](MaterialProps& p) { p.hp = 6000; p.texture = TEX_SPARKLE; p.conductive = true; });
    mk3("diamond_dust", P, C(180, 236, 250), 8, [](MaterialProps& p) { p.hp = 9000; p.texture = TEX_CRYSTAL; p.glow = 0.25f; });
    mk3("charcoal", P, C(44, 40, 44), 5, [](MaterialProps& p) { p.hp = 800; p.texture = TEX_EMBER; p.burnable = true; p.fire_hp = 600; p.autoignition_temperature = 36; p.generates_flames = 0.02f; });
    mk3("sawdust", P, C(206, 170, 112), 4, [](MaterialProps& p) { p.hp = 300; p.texture = TEX_GRAIN; p.burnable = true; p.fire_hp = 14; p.autoignition_temperature = 12; p.generates_flames = 0.25f; });
    mk3("chalk", P, C(236, 236, 230), 5, [](MaterialProps& p) { p.hp = 600; p.texture = TEX_SNOW; });
    mk3("glass_shards", P, C(176, 214, 226, 200), 6, [](MaterialProps& p) { p.hp = 800; p.texture = TEX_CRYSTAL; });
    // -- liquids
    mk3("milk", L, C(240, 240, 232, 235), 4.0f, [](MaterialProps& p) { p.flow_distance = 8; p.tags = TAG_EXTINGUISH | TAG_IMPURE; p.stain = STAIN_WET; p.texture = TEX_WATER; });
    mk3("pea_soup", L, C(110, 150, 66, 235), 4.2f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.tags = TAG_IMPURE; p.texture = TEX_BUBBLE; });
    mk3("sima", L, C(226, 186, 90, 215), 3.6f, [](MaterialProps& p) { p.flow_distance = 8; p.tags = TAG_EXTINGUISH | TAG_IMPURE; p.stain = STAIN_WET; p.texture = TEX_WATER; });
    mk3("blood_cold", L, C(110, 36, 90, 230), 4.1f, [](MaterialProps& p) { p.flow_distance = 5; p.tags = TAG_ORGANIC | TAG_IMPURE | TAG_BLOOD; p.stain = STAIN_BLOOD; p.texture = TEX_WATER; });
    mk3("blood_fungi", L, C(84, 170, 150, 230), 4.1f, [](MaterialProps& p) { p.flow_distance = 5; p.tags = TAG_ORGANIC | TAG_IMPURE | TAG_BLOOD; p.stain = STAIN_BLOOD; p.texture = TEX_WATER; p.glow = 0.3f; });
    mk3("molten_copper", L, C(255, 150, 90), 5.0f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 70; p.glow = 0.85f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk3("molten_silver", L, C(235, 235, 250), 5.0f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 70; p.glow = 0.85f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk3("molten_brass", L, C(255, 206, 100), 5.0f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 70; p.glow = 0.85f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk3("molten_steel", L, C(255, 180, 130), 5.0f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 80; p.glow = 0.9f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk3("liquid_fire_weak", L, C(255, 170, 70, 225), 1.0f, [](MaterialProps& p) { p.flow_distance = 6; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 30; p.generates_flames = 0.02f; p.glow = 0.7f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    magic("random_polymorphine", C(220, 100, 250, 215), 4.15f, FX_NONE, 0.6f);
    magic("unstable_polymorphine", C(200, 90, 230, 215), 4.16f, FX_NONE, 0.7f);
    magic("ambrosia", C(255, 240, 180, 215), 4.0f, FX_HEAL, 0.8f);
    magic("invisiblium", C(120, 130, 150, 120), 4.0f, FX_NONE, 0.2f);
    magic("mana_potion", C(70, 130, 255, 215), 4.0f, FX_NONE, 0.7f);
    // -- gases
    mk3("radioactive_gas", G, C(140, 240, 90, 110), 0.9f, [](MaterialProps& p) { p.lifetime = 700; p.gas_up = 0.4f; p.gas_side = 0.8f; p.tags = TAG_POISON; p.stain = STAIN_TOXIC; p.glow = 0.5f; });
    mk3("smoke_magic", G, C(170, 120, 230, 110), 0.9f, [](MaterialProps& p) { p.lifetime = 240; p.gas_up = 0.6f; p.gas_side = 0.8f; p.glow = 0.4f; });
    mk3("smoke_explosion", G, C(50, 46, 52, 170), 0.9f, [](MaterialProps& p) { p.lifetime = 300; p.gas_up = 0.7f; p.gas_side = 0.7f; });
    mk3("spore_gas", G, C(120, 230, 210, 100), 0.9f, [](MaterialProps& p) { p.lifetime = 600; p.gas_up = 0.3f; p.gas_side = 0.9f; p.glow = 0.4f; });
    mk3("plasma_gas", G, C(255, 200, 255, 120), 0.8f, [](MaterialProps& p) { p.lifetime = 120; p.gas_up = 0.8f; p.gas_side = 0.8f; p.glow = 1.0f; });
    // -- reactions for the new roster
    R(M("sodium"), M("water"), id("fire"), id("methane"), 0.35f);                // sodium + water: flames and gas
    R(M("water"), M("sodium"), MAT_KEEP, MATERIAL_NONE, 0.05f);
    R(M("molten_copper"), M("water"), id("copper"), id("steam"), 0.25f);
    R(M("molten_silver"), M("water"), id("silver"), id("steam"), 0.25f);
    R(M("molten_brass"), M("water"), id("brass"), id("steam"), 0.25f);
    R(M("molten_steel"), M("water"), id("steel"), id("steam"), 0.25f);
    R(M("mud"), M("fire"), id("sandstone"), MAT_KEEP, 0.02f);                    // baked mud
    R(M("water"), M("soil"), id("mud"), MAT_KEEP, 0.01f);
    R(M("water"), M("sawdust"), MAT_KEEP, id("mud"), 0.01f);
    R(M("radioactive_gas"), M("fire"), MATERIAL_NONE, MAT_KEEP, 0.3f);
    R(M("lava"), M("sand"), MAT_KEEP, id("glass"), 0.01f);                       // lava vitrifies sand
    R(M("lava"), M("copper"), MAT_KEEP, id("molten_copper"), 0.04f);
    R(M("lava"), M("silver"), MAT_KEEP, id("molten_silver"), 0.04f);
    R(M("lava"), M("brass"), MAT_KEEP, id("molten_brass"), 0.04f);
    R(M("lava"), M("gold"), MAT_KEEP, id("molten_gold"), 0.04f);

    // ======================= part four: geology, metallurgy, kitchen, chemistry =======================
    // Appended after everything above so existing material ids (and saved games) keep their numbers.
    auto mk4 = [&](const char* name, CellType t, Color col, f32 density, auto&& fn) {
        if (find_by_name(name) != MATERIAL_NONE) return;
        mk(name, t, col, density, fn);
    };
    // -- solids: stone and ground
    mk4("limestone", S, C(206, 200, 178), 8, [](MaterialProps& p) { p.durability = 3; p.hp = 15000; p.texture = TEX_ROCK; p.tags = TAG_CORRODIBLE; });
    mk4("slate", S, C(84, 92, 104), 9, [](MaterialProps& p) { p.durability = 5; p.hp = 25000; p.texture = TEX_ROCK; p.tags = TAG_CORRODIBLE; });
    mk4("cobblestone", S, C(112, 110, 108), 10, [](MaterialProps& p) { p.durability = 4; p.hp = 20000; p.texture = TEX_BRICK; p.tags = TAG_CORRODIBLE | TAG_BODY; p.body_density = 2.2f; });
    mk4("pumice", S, C(168, 160, 150), 3, [](MaterialProps& p) { p.durability = 1; p.hp = 200; p.texture = TEX_ROCK; p.tags = TAG_CORRODIBLE | TAG_BODY; p.body_density = 0.4f; });
    mk4("ancient_stone", S, C(88, 84, 74), 10, [](MaterialProps& p) { p.durability = 10; p.hp = 150000; p.texture = TEX_BRICK; p.glow = 0.05f; });
    mk4("ember_rock", S, C(120, 52, 36), 10, [](MaterialProps& p) { p.durability = 4; p.hp = 5000; p.texture = TEX_EMBER; p.glow = 0.4f; p.tags = TAG_CORRODIBLE; });
    mk4("clay", S, C(168, 120, 92), 7, [](MaterialProps& p) { p.durability = 2; p.hp = 600; p.texture = TEX_GRAIN; p.tags = TAG_CORRODIBLE; });
    mk4("terracotta", S, C(196, 106, 70), 9, [](MaterialProps& p) { p.durability = 4; p.hp = 6000; p.texture = TEX_BRICK; p.tags = TAG_CORRODIBLE | TAG_BODY; p.body_density = 1.6f; });
    mk4("ceramic", S, C(232, 228, 214), 9, [](MaterialProps& p) { p.durability = 5; p.hp = 8000; p.texture = TEX_CRYSTAL; p.tags = TAG_BODY; p.body_density = 1.8f; p.color_variation = 6; });
    mk4("asphalt", S, C(48, 48, 54), 8, [](MaterialProps& p) { p.durability = 5; p.hp = 20000; p.texture = TEX_ROCK; p.burnable = true; p.fire_hp = 900; p.autoignition_temperature = 90; p.generates_smoke = 0.08f; p.generates_flames = 0.01f; p.tags = TAG_CORRODIBLE; });
    mk4("permafrost", S, C(138, 156, 170), 9, [](MaterialProps& p) { p.durability = 4; p.hp = 5000; p.texture = TEX_ICE; p.tags = TAG_CORRODIBLE | TAG_MELTABLE; p.solid_friction = 0.2f; });
    mk4("glacier_ice", S, C(150, 214, 240, 225), 6, [](MaterialProps& p) { p.durability = 3; p.hp = 2000; p.texture = TEX_ICE; p.slippery = 1.0f; p.tags = TAG_MELTABLE | TAG_BODY; p.body_density = 0.9f; p.solid_friction = 0.04f; p.color_variation = 8; });
    // -- solids: crystals, glass and gems
    mk4("quartz", S, C(238, 232, 240, 235), 6, [](MaterialProps& p) { p.durability = 6; p.hp = 5000; p.texture = TEX_CRYSTAL; p.glow = 0.2f; p.color_variation = 24; });
    mk4("amethyst", S, C(158, 96, 220, 235), 8, [](MaterialProps& p) { p.durability = 5; p.hp = 3000; p.texture = TEX_CRYSTAL; p.glow = 0.45f; p.color_variation = 26; });
    mk4("gem_purple", S, C(170, 80, 255, 240), 8, [](MaterialProps& p) { p.durability = 5; p.hp = 3000; p.texture = TEX_CRYSTAL; p.glow = 0.5f; });
    mk4("gem_yellow", S, C(255, 224, 70, 240), 8, [](MaterialProps& p) { p.durability = 5; p.hp = 3000; p.texture = TEX_CRYSTAL; p.glow = 0.5f; });
    mk4("neon_glass", S, C(90, 255, 230, 200), 6, [](MaterialProps& p) { p.durability = 1; p.hp = 100; p.texture = TEX_CRYSTAL; p.glow = 0.95f; p.tags = TAG_BODY; p.body_density = 1.0f; });
    mk4("amber", S, C(224, 150, 40, 225), 6, [](MaterialProps& p) { p.durability = 3; p.hp = 1500; p.texture = TEX_CRYSTAL; p.glow = 0.15f; p.burnable = true; p.fire_hp = 500; p.autoignition_temperature = 70; p.generates_smoke = 0.04f; p.tags = TAG_ORGANIC; });
    // -- solids: metals
    mk4("iron", S, C(122, 126, 136), 10, [](MaterialProps& p) { p.durability = 9; p.hp = 60000; p.texture = TEX_METAL; p.conductive = true; p.tags = TAG_METAL | TAG_CORRODIBLE | TAG_BODY; p.body_density = 3.6f; p.solid_friction = 0.4f; });
    mk4("bronze", S, C(190, 134, 66), 10, [](MaterialProps& p) { p.durability = 8; p.hp = 40000; p.texture = TEX_METAL; p.conductive = true; p.tags = TAG_METAL | TAG_BODY; p.body_density = 3.4f; });
    mk4("copper_block", S, C(204, 112, 68), 9, [](MaterialProps& p) { p.durability = 6; p.hp = 20000; p.texture = TEX_METAL; p.conductive = true; p.tags = TAG_METAL | TAG_CORRODIBLE | TAG_BODY; p.body_density = 3.2f; });
    mk4("lead", S, C(92, 98, 112), 11, [](MaterialProps& p) { p.durability = 7; p.hp = 30000; p.texture = TEX_METAL; p.conductive = true; p.tags = TAG_METAL | TAG_CORRODIBLE | TAG_BODY; p.body_density = 5.0f; p.color_variation = 8; });
    mk4("tin", S, C(186, 192, 200), 8, [](MaterialProps& p) { p.durability = 5; p.hp = 12000; p.texture = TEX_METAL; p.conductive = true; p.tags = TAG_METAL | TAG_CORRODIBLE | TAG_BODY; p.body_density = 2.6f; });
    mk4("titanium", S, C(168, 176, 190), 10, [](MaterialProps& p) { p.durability = 12; p.hp = 200000; p.texture = TEX_METAL; p.conductive = true; p.tags = TAG_BODY; p.body_density = 3.0f; p.color_variation = 8; });
    // -- solids: plants, organics and craft materials
    mk4("bamboo", S, C(150, 176, 82), 4, [](MaterialProps& p) { p.durability = 2; p.hp = 300; p.texture = TEX_WOOD; p.burnable = true; p.fire_hp = 260; p.autoignition_temperature = 24; p.generates_flames = 0.04f; p.tags = TAG_ORGANIC | TAG_CORRODIBLE | TAG_BODY; p.body_density = 0.5f; });
    mk4("bark", S, C(84, 60, 40), 4, [](MaterialProps& p) { p.durability = 2; p.hp = 250; p.texture = TEX_WOOD; p.burnable = true; p.fire_hp = 300; p.autoignition_temperature = 28; p.generates_smoke = 0.03f; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk4("thatch", S, C(196, 170, 96), 2, [](MaterialProps& p) { p.durability = 1; p.hp = 60; p.texture = TEX_GRAIN; p.burnable = true; p.fire_hp = 40; p.autoignition_temperature = 10; p.generates_flames = 0.2f; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk4("leaves", S, C(78, 150, 58), 2, [](MaterialProps& p) { p.durability = 1; p.hp = 40; p.texture = TEX_MOSS; p.burnable = true; p.fire_hp = 36; p.autoignition_temperature = 16; p.generates_flames = 0.12f; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk4("honeycomb", S, C(236, 176, 50), 4, [](MaterialProps& p) { p.durability = 1; p.hp = 120; p.texture = TEX_BUBBLE; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });
    mk4("rubber", S, C(40, 40, 46), 5, [](MaterialProps& p) { p.durability = 2; p.hp = 800; p.texture = TEX_GRAIN; p.solid_friction = 0.95f; p.solid_restitution = 0.8f; p.burnable = true; p.fire_hp = 400; p.autoignition_temperature = 70; p.generates_smoke = 0.2f; p.tags = TAG_BODY; p.body_density = 1.1f; });
    mk4("mycelium_wall", S, C(206, 170, 196), 4, [](MaterialProps& p) { p.durability = 2; p.hp = 250; p.texture = TEX_FLESH; p.glow = 0.28f; p.tags = TAG_ORGANIC | TAG_CORRODIBLE; });

    // -- powders
    mk4("ash", P, C(150, 146, 148), 3, [](MaterialProps& p) { p.hp = 200; p.texture = TEX_GRAIN; p.slide = 0.95f; p.liquid_gravity = 0.14f; p.color_variation = 20; });
    mk4("cinders", P, C(84, 72, 70), 4, [](MaterialProps& p) { p.hp = 300; p.texture = TEX_EMBER; p.glow = 0.1f; p.burnable = true; p.fire_hp = 300; p.autoignition_temperature = 60; p.generates_flames = 0.01f; });
    mk4("ember_dust", P, C(255, 120, 46), 4, [](MaterialProps& p) { p.hp = 300; p.texture = TEX_EMBER; p.on_fire = true; p.fire_hp = 500; p.glow = 0.6f; p.temperature_of_fire = 22; p.generates_flames = 0.02f; p.tags |= TAG_HEAT; });
    mk4("clay_powder", P, C(176, 132, 102), 6, [](MaterialProps& p) { p.hp = 700; p.texture = TEX_GRAIN; p.slide = 0.8f; p.tags |= TAG_CORRODIBLE; });
    mk4("red_sand", P, C(204, 112, 68), 6, [](MaterialProps& p) { p.hp = 800; p.texture = TEX_GRAIN; p.tags |= TAG_CORRODIBLE; });
    mk4("black_sand", P, C(46, 42, 56), 7, [](MaterialProps& p) { p.hp = 900; p.texture = TEX_GRAIN; p.tags |= TAG_CORRODIBLE; });
    mk4("pumice_dust", P, C(184, 176, 166), 3, [](MaterialProps& p) { p.hp = 200; p.texture = TEX_GRAIN; p.liquid_gravity = 0.12f; });
    mk4("quicklime", P, C(244, 242, 236), 6, [](MaterialProps& p) { p.hp = 700; p.texture = TEX_SNOW; p.tags |= TAG_CORRODIBLE; });
    mk4("saltpeter", P, C(226, 232, 238), 6, [](MaterialProps& p) { p.hp = 700; p.texture = TEX_SNOW; });
    mk4("thermite", P, C(170, 70, 50), 8, [](MaterialProps& p) { p.hp = 1000; p.texture = TEX_GRAIN; p.burnable = true; p.fire_hp = 140; p.autoignition_temperature = 22; p.temperature_of_fire = 150; p.generates_flames = 0.4f; p.glow = 0.3f; });
    mk4("iron_filings", P, C(98, 102, 112), 8, [](MaterialProps& p) { p.hp = 4000; p.texture = TEX_SPARKLE; p.conductive = true; p.tags |= TAG_METAL; });
    mk4("lead_dust", P, C(104, 110, 124), 10, [](MaterialProps& p) { p.hp = 4000; p.texture = TEX_GRAIN; p.conductive = true; p.tags |= TAG_POISON; });
    mk4("coal_dust", P, C(36, 34, 40), 5, [](MaterialProps& p) { p.hp = 300; p.texture = TEX_EMBER; p.burnable = true; p.fire_hp = 20; p.autoignition_temperature = 14; p.temperature_of_fire = 30; p.generates_flames = 0.3f;
        p.explosive = true; p.explosion_radius = 5; p.explosion_power = 1.0f; p.tags |= TAG_EXPLOSIVE; });
    mk4("flour", P, C(240, 232, 214), 4, [](MaterialProps& p) { p.hp = 300; p.texture = TEX_SNOW; p.liquid_gravity = 0.14f; p.burnable = true; p.fire_hp = 8; p.autoignition_temperature = 10; p.temperature_of_fire = 28; p.generates_flames = 0.4f;
        p.explosive = true; p.explosion_radius = 6; p.explosion_power = 1.4f; p.tags |= TAG_EXPLOSIVE | TAG_ORGANIC; });
    mk4("sugar", P, C(250, 248, 244), 5, [](MaterialProps& p) { p.hp = 400; p.texture = TEX_SNOW; p.burnable = true; p.fire_hp = 40; p.autoignition_temperature = 40; p.generates_smoke = 0.1f; p.tags |= TAG_ORGANIC; });
    mk4("pollen", P, C(246, 224, 80), 2, [](MaterialProps& p) { p.hp = 100; p.texture = TEX_SNOW; p.glow = 0.15f; p.liquid_gravity = 0.06f; p.slide = 0.7f; p.burnable = true; p.fire_hp = 6; p.autoignition_temperature = 8; p.generates_flames = 0.3f; p.tags |= TAG_ORGANIC; });
    mk4("fertilizer", P, C(96, 84, 52), 5, [](MaterialProps& p) { p.hp = 500; p.texture = TEX_GRAIN; p.burnable = true; p.fire_hp = 60; p.autoignition_temperature = 50; p.generates_smoke = 0.06f; p.tags |= TAG_ORGANIC | TAG_CORRODIBLE; });
    mk4("dried_moss", P, C(138, 142, 80), 3, [](MaterialProps& p) { p.hp = 200; p.texture = TEX_MOSS; p.burnable = true; p.fire_hp = 24; p.autoignition_temperature = 12; p.generates_flames = 0.2f; p.tags |= TAG_ORGANIC; });
    mk4("glitter", P, C(255, 190, 255), 5, [](MaterialProps& p) { p.hp = 800; p.texture = TEX_SPARKLE; p.glow = 0.35f; p.color_variation = 40; });
    mk4("stardust", P, C(190, 200, 255), 4, [](MaterialProps& p) { p.hp = 600; p.texture = TEX_SPARKLE; p.glow = 0.65f; p.liquid_gravity = 0.1f; p.color_variation = 36; p.tags |= TAG_MAGIC; });

    // -- liquids
    mk4("honey", L, C(232, 164, 40, 235), 4.6f, [](MaterialProps& p) { p.flow_distance = 1; p.stickyness = 0.9f; p.tags = TAG_ORGANIC; p.texture = TEX_BUBBLE; p.glow = 0.12f; });
    mk4("tar", L, C(26, 24, 30, 245), 5.5f, [](MaterialProps& p) { p.flow_distance = 1; p.stickyness = 0.93f; p.burnable = true; p.fire_hp = 1200; p.autoignition_temperature = 60; p.temperature_of_fire = 30; p.generates_smoke = 0.12f; p.generates_flames = 0.03f; p.tags = TAG_IMPURE; p.texture = TEX_BUBBLE; p.color_variation = 6; });
    mk4("glue", L, C(236, 230, 206, 235), 4.8f, [](MaterialProps& p) { p.flow_distance = 1; p.stickyness = 0.95f; p.tags = TAG_IMPURE; p.texture = TEX_BUBBLE; });
    mk4("sap", L, C(212, 170, 70, 235), 4.4f, [](MaterialProps& p) { p.flow_distance = 2; p.stickyness = 0.85f; p.burnable = true; p.fire_hp = 300; p.autoignition_temperature = 30; p.generates_smoke = 0.05f; p.tags = TAG_ORGANIC | TAG_IMPURE; p.texture = TEX_BUBBLE; });
    mk4("mercury", L, C(202, 208, 218, 245), 13.5f, [](MaterialProps& p) { p.flow_distance = 6; p.conductive = true; p.tags = TAG_POISON | TAG_METAL; p.stain = STAIN_TOXIC; p.texture = TEX_WATER; p.color_variation = 20; });
    mk4("napalm", L, C(236, 150, 60, 235), 3.2f, [](MaterialProps& p) { p.flow_distance = 2; p.stickyness = 0.8f; p.burnable = true; p.fire_hp = 900; p.autoignition_temperature = 20; p.temperature_of_fire = 60; p.generates_flames = 0.12f; p.generates_smoke = 0.04f; p.glow = 0.15f; p.tags = TAG_IMPURE; p.texture = TEX_BUBBLE; });
    mk4("petrol", L, C(236, 214, 120, 205), 0.9f, [](MaterialProps& p) { p.flow_distance = 9; p.burnable = true; p.fire_hp = 30; p.autoignition_temperature = 8; p.temperature_of_fire = 40; p.generates_flames = 0.5f; p.generates_smoke = 0.03f; p.tags = TAG_IMPURE; p.texture = TEX_WATER; });
    mk4("crude_oil", L, C(44, 34, 28, 240), 1.05f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.4f; p.burnable = true; p.fire_hp = 600; p.autoignition_temperature = 36; p.temperature_of_fire = 30; p.generates_smoke = 0.08f; p.stain = STAIN_OIL; p.tags = TAG_IMPURE; p.texture = TEX_WATER; });
    mk4("ink", L, C(24, 28, 70, 240), 4.0f, [](MaterialProps& p) { p.flow_distance = 8; p.tags = TAG_EXTINGUISH | TAG_IMPURE; p.stain = STAIN_WET; p.texture = TEX_WATER; });
    mk4("wine", L, C(130, 28, 60, 225), 3.9f, [](MaterialProps& p) { p.flow_distance = 8; p.tags = TAG_EXTINGUISH | TAG_IMPURE; p.stain = STAIN_WET; p.texture = TEX_WATER; });
    mk4("beer", L, C(222, 168, 54, 215), 3.95f, [](MaterialProps& p) { p.flow_distance = 8; p.tags = TAG_EXTINGUISH | TAG_IMPURE; p.stain = STAIN_WET; p.texture = TEX_WATER; });
    mk4("dirty_water", L, C(110, 100, 66, 225), 4.0f, [](MaterialProps& p) { p.flow_distance = 7; p.tags = TAG_EXTINGUISH | TAG_WATER | TAG_IMPURE; p.stain = STAIN_WET; p.texture = TEX_WATER; });
    mk4("fungal_juice", L, C(90, 220, 190, 220), 4.0f, [](MaterialProps& p) { p.flow_distance = 6; p.tags = TAG_ORGANIC | TAG_IMPURE; p.stain = STAIN_WET; p.glow = 0.35f; p.texture = TEX_BUBBLE; });
    mk4("slime_blue", L, C(90, 150, 240, 225), 5.0f, [](MaterialProps& p) { p.flow_distance = 2; p.stickyness = 0.7f; p.tags = TAG_EXTINGUISH | TAG_SLIME | TAG_IMPURE; p.stain = STAIN_SLIME; p.texture = TEX_BUBBLE; p.glow = 0.5f; p.color_variation = 16; });
    mk4("acid_strong", L, C(190, 255, 60, 230), 2.95f, [](MaterialProps& p) { p.flow_distance = 7; p.conductive = true; p.tags = TAG_ACID | TAG_IMPURE; p.stain = STAIN_TOXIC; p.texture = TEX_BUBBLE; p.glow = 0.5f; p.color_variation = 16; });
    mk4("liquid_nitrogen", L, C(190, 230, 255, 200), 2.8f, [](MaterialProps& p) { p.flow_distance = 9; p.texture = TEX_ICE; p.glow = 0.12f; });
    mk4("molten_iron", L, C(255, 170, 110), 5.5f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 90; p.glow = 0.95f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk4("molten_lead", L, C(200, 190, 210), 5.6f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 50; p.glow = 0.6f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk4("molten_bronze", L, C(255, 176, 80), 5.2f, [](MaterialProps& p) { p.flow_distance = 3; p.stickyness = 0.5f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 75; p.glow = 0.85f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk4("magma", L, C(255, 70, 10), 6.2f, [](MaterialProps& p) { p.flow_distance = 2; p.stickyness = 0.75f; p.on_fire = true; p.fire_hp = -1; p.temperature_of_fire = 160; p.glow = 1.0f; p.tags = TAG_HEAT; p.texture = TEX_LAVA; });
    mk4("holy_water", L, C(210, 240, 255, 205), 4.0f, [](MaterialProps& p) { p.flow_distance = 8; p.tags = TAG_EXTINGUISH | TAG_WATER | TAG_MAGIC; p.stain = STAIN_WET; p.body_effect = FX_HEAL; p.glow = 0.35f; p.texture = TEX_WATER; });
    mk4("cursed_water", L, C(56, 30, 80, 225), 4.0f, [](MaterialProps& p) { p.flow_distance = 7; p.tags = TAG_EXTINGUISH | TAG_WATER | TAG_MAGIC | TAG_POISON; p.stain = STAIN_TOXIC; p.glow = 0.2f; p.texture = TEX_BUBBLE; });
    mk4("ectoplasm", L, C(180, 255, 240, 160), 4.5f, [](MaterialProps& p) { p.flow_distance = 4; p.stickyness = 0.3f; p.tags = TAG_MAGIC | TAG_IMPURE; p.glow = 0.6f; p.texture = TEX_BUBBLE; });
    mk4("ichor", L, C(220, 40, 120, 225), 4.2f, [](MaterialProps& p) { p.flow_distance = 5; p.tags = TAG_MAGIC | TAG_IMPURE | TAG_BLOOD; p.stain = STAIN_BLOOD; p.glow = 0.5f; p.texture = TEX_BUBBLE; });
    mk4("liquid_light", L, C(255, 250, 200, 215), 3.0f, [](MaterialProps& p) { p.flow_distance = 8; p.tags = TAG_MAGIC; p.glow = 1.0f; p.texture = TEX_WATER; });

    // -- gases
    mk4("hydrogen", G, C(200, 220, 255, 50), 0.1f, [](MaterialProps& p) { p.gas_up = 0.95f; p.gas_side = 0.9f; p.burnable = true; p.fire_hp = 3; p.autoignition_temperature = 4; p.temperature_of_fire = 40; p.generates_flames = 0.6f; p.requires_oxygen = false;
        p.explosive = true; p.explosion_radius = 9; p.explosion_power = 2.4f; p.tags = TAG_EXPLOSIVE; });
    mk4("chlorine", G, C(190, 230, 80, 110), 1.2f, [](MaterialProps& p) { p.lifetime = 600; p.gas_up = 0.1f; p.gas_side = 0.8f; p.tags = TAG_POISON; p.stain = STAIN_TOXIC; p.glow = 0.1f; });
    mk4("carbon_dioxide", G, C(150, 160, 170, 60), 1.4f, [](MaterialProps& p) { p.lifetime = 0; p.gas_up = 0.05f; p.gas_side = 0.7f; });
    mk4("frost_vapor", G, C(200, 235, 255, 110), 0.9f, [](MaterialProps& p) { p.lifetime = 200; p.gas_up = 0.25f; p.gas_side = 0.9f; p.glow = 0.1f; });
    mk4("dust_cloud", G, C(150, 130, 108, 90), 1.0f, [](MaterialProps& p) { p.lifetime = 260; p.gas_up = 0.1f; p.gas_side = 0.9f; });
    mk4("fog", G, C(224, 230, 238, 70), 1.0f, [](MaterialProps& p) { p.lifetime = 500; p.gas_up = 0.1f; p.gas_side = 0.9f; });
    mk4("wisp", G, C(190, 255, 220, 120), 0.7f, [](MaterialProps& p) { p.lifetime = 400; p.gas_up = 0.3f; p.gas_side = 0.9f; p.glow = 1.0f; p.tags = TAG_MAGIC; });
    mk4("nerve_gas", G, C(200, 120, 220, 100), 1.1f, [](MaterialProps& p) { p.lifetime = 500; p.gas_up = 0.15f; p.gas_side = 0.8f; p.tags = TAG_POISON; p.stain = STAIN_TOXIC; p.glow = 0.2f; });

    // -- burnt remains and phase changes that need the new ids
    {
        MaterialId ash = find_by_name("ash");
        for (const char* n : {"thatch", "leaves", "bamboo", "bark", "dried_moss", "pollen", "flour", "sugar", "fertilizer", "cinders", "ember_dust"})
            m_materials[find_by_name(n)].on_fire_convert_to = ash;
        m_materials[find_by_name("thermite")].on_fire_convert_to = find_by_name("molten_iron");
        m_materials[find_by_name("permafrost")].melts_to = find_by_name("water");
        m_materials[find_by_name("glacier_ice")].melts_to = find_by_name("water");
        m_materials[find_by_name("frost_vapor")].lifetime_end_to = find_by_name("water");
        m_materials[find_by_name("frost_vapor")].lifetime_end_prob = 0.3f;
        m_materials[find_by_name("dust_cloud")].lifetime_end_to = find_by_name("ash");
        m_materials[find_by_name("dust_cloud")].lifetime_end_prob = 0.1f;
        m_dirty = true;
    }

    // -- alchemy for the new roster
    R(M("quicklime"), M("water"), id("chalk"), id("steam"), 0.2f);                       // slaking: chalk + flash of steam
    R(M("iron_filings"), M("water"), id("rust"), MAT_KEEP, 0.003f);
    R(M("iron"), M("water"), id("rusted_steel"), MAT_KEEP, 0.002f);
    R(M("ash"), M("water"), id("mud"), MAT_KEEP, 0.01f);
    R(M("ember_dust"), T(TAG_EXTINGUISH), id("ash"), id("steam"), 0.5f);
    // cold things
    R(M("liquid_nitrogen"), M("water"), MAT_KEEP, id("ice"), 0.5f);
    R(M("liquid_nitrogen"), M("blood"), MAT_KEEP, id("ice"), 0.3f);
    R(M("liquid_nitrogen"), M("slime"), MAT_KEEP, id("ice"), 0.3f);
    R(M("liquid_nitrogen"), M("lava"), MAT_KEEP, id("obsidian"), 0.4f);
    R(M("liquid_nitrogen"), M("steam"), MAT_KEEP, id("water"), 0.25f);
    R(M("fire"), M("liquid_nitrogen"), MATERIAL_NONE, MAT_KEEP, 0.9f);
    R(M("frost_vapor"), M("water"), MAT_KEEP, id("ice"), 0.05f);
    R(M("fire"), M("frost_vapor"), MATERIAL_NONE, MAT_KEEP, 0.5f);
    R(M("fire"), M("carbon_dioxide"), MATERIAL_NONE, MAT_KEEP, 0.6f);                    // CO2 smothers flames
    R(M("chlorine"), M("water"), MATERIAL_NONE, id("poison"), 0.02f);
    // hot things
    R(M("lava"), M("lead"), MAT_KEEP, id("molten_lead"), 0.012f);
    R(M("lava"), M("lead_dust"), MAT_KEEP, id("molten_lead"), 0.08f);
    R(M("lava"), M("iron"), MAT_KEEP, id("molten_iron"), 0.008f);
    R(M("lava"), M("iron_filings"), MAT_KEEP, id("molten_iron"), 0.08f);
    R(M("lava"), M("bronze"), MAT_KEEP, id("molten_bronze"), 0.01f);
    R(M("lava"), M("limestone"), MAT_KEEP, id("quicklime"), 0.008f);                    // calcination
    R(M("lava"), M("clay"), MAT_KEEP, id("ceramic"), 0.03f);                            // kiln
    R(M("lava"), M("clay_powder"), MAT_KEEP, id("terracotta"), 0.03f);
    R(M("molten_iron"), M("water"), id("iron"), id("steam"), 0.25f);
    R(M("molten_lead"), M("water"), id("lead"), id("steam"), 0.25f);
    R(M("molten_bronze"), M("water"), id("bronze"), id("steam"), 0.25f);
    R(M("magma"), M("water"), id("obsidian"), id("steam"), 0.5f);
    R(M("magma"), M("rock"), MAT_KEEP, id("magma"), 0.006f);
    R(M("magma"), M("sand"), MAT_KEEP, id("glass"), 0.04f);
    // acids
    R(M("acid_strong"), T(TAG_CORRODIBLE), MAT_KEEP, MATERIAL_NONE, 0.12f);
    R(M("acid_strong"), M("water"), id("acid"), MAT_KEEP, 0.02f);
    // magic
    R(M("holy_water"), M("cursed_water"), id("water"), id("water"), 0.3f);
    R(M("stardust"), M("water"), MATERIAL_NONE, id("mana_potion"), 0.01f);
}

} // namespace vampphysics
