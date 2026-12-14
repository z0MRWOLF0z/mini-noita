#pragma once
// Playable layer on top of the cell engine: software renderer with lighting and
// bloom, customizable wizard, wands/spells, enemies, procedural world, HUD.
// Platform independent. A Win32 shell and a headless driver sit on top of Game.

#include <array>
#include "vampphysics/simulation.h"
#include "vampphysics/character.h"
#include "vampphysics/pixelbody.h"
#include <memory>
#include <string>
#include <vector>

namespace vampphysics::play {

constexpr int VIEW_W = 480;   // internal resolution: 1 cell = 1 pixel
constexpr int VIEW_H = 270;

// ---------------------------------------------------------------- canvas ----
struct Canvas {
    int w = 0, h = 0;
    std::vector<u8> px;   // RGBA
    void resize(int W, int H) { w = W; h = H; px.assign((size_t)W * H * 4, 0); }
    bool in(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
    void put(int x, int y, u8 r, u8 g, u8 b) {
        if (!in(x, y)) return;
        u8* p = &px[((size_t)y * w + x) * 4]; p[0] = r; p[1] = g; p[2] = b; p[3] = 255;
    }
    void put(int x, int y, Color c) { put(x, y, c.r, c.g, c.b); }
    void blend(int x, int y, u8 r, u8 g, u8 b, float a) {   // normal alpha blend
        if (!in(x, y)) return;
        u8* p = &px[((size_t)y * w + x) * 4];
        p[0] = (u8)(p[0] + (r - p[0]) * a); p[1] = (u8)(p[1] + (g - p[1]) * a); p[2] = (u8)(p[2] + (b - p[2]) * a);
    }
    void add(int x, int y, float r, float g, float b) {      // additive, saturating
        if (!in(x, y)) return;
        u8* p = &px[((size_t)y * w + x) * 4];
        p[0] = (u8)std::min(255.f, p[0] + r); p[1] = (u8)std::min(255.f, p[1] + g); p[2] = (u8)std::min(255.f, p[2] + b);
    }
    Color get(int x, int y) const {
        if (!in(x, y)) return Color{0, 0, 0};
        const u8* p = &px[((size_t)y * w + x) * 4]; return Color{p[0], p[1], p[2]};
    }
};

// ----------------------------------------------------------------- input ----
enum Key { K_LEFT, K_RIGHT, K_UP, K_DOWN, K_FIRE, K_ALT, K_1, K_2, K_3, K_4, K_CUSTOM, K_BUILD, K_RESPAWN,
           K_SAVE, K_LOAD, K_DEBUG, K_PREV, K_NEXT, K_ENTER, K_RANDOM, K_ESC, K_KICK, K_COUNT };
struct Input {
    bool held[K_COUNT] = {};
    int mx = VIEW_W / 2, my = VIEW_H / 2;   // mouse in internal canvas pixels
    int wheel = 0;                           // +1 / -1 per notch since last tick
};

// --------------------------------------------------- customizable wizard ----
struct PlayerLook {
    int hat = 0;        // 0 wizard, 1 hood, 2 cap, 3 crown, 4 horned, 5 bare, 6 floppy
    int hat_col = 3;
    int robe = 4;
    int trim = 9;
    int skin = 1;
    int hair = 2;
    int beard = 1;      // 0 none, 1 short, 2 long, 3 braid
    int boots = 12;
    int magic = 0;      // wand/spell glow + player light colour
    int robe_style = 0; // 0 plain, 1 striped, 2 starry
    static constexpr int HATS = 7, BEARDS = 4, ROBE_STYLES = 3;
    static Color cloth(int i);  static int cloth_count();
    static Color skin_c(int i); static int skin_count();
    static Color hair_c(int i); static int hair_count();
    static Color magic_c(int i); static int magic_count();
    void randomize(Rng& r);
};

struct Pose {
    int facing = 1;           // +1 right, -1 left
    float walk = 0;           // walk phase (radians)
    bool moving = false;
    bool levitating = false;
    bool casting = false;
    float aim_x = 1, aim_y = 0;   // unit aim vector
    bool burning = false;
    float hurt = 0;           // 0..1 white flash
    float time = 0;
    float vy = 0;
};
// Draws the wizard with feet at (fx, fy). Returns the wand tip position.
Vec2f draw_wizard(Canvas& c, int fx, int fy, const PlayerLook& look, const Pose& pose);

// ---------------------------------------------------------- spells / wands ----
enum SpellId : u8 {
    SP_NONE = 0, SP_SPARK, SP_FIREBOLT, SP_DIG, SP_BOMB, SP_WATER, SP_OIL, SP_ACID, SP_FROST, SP_LIGHTNING,
    SP_DOUBLE, SP_SPEED, SP_DAMAGE, SP_TRIGGER,
    // appended (ids above stay stable for saves)
    SP_LAVA, SP_SLIME, SP_BLOOD, SP_POISON, SP_ALCOHOL, SP_SAND, SP_GUNPOWDER, SP_SNOW, SP_CEMENT, SP_MIDAS,
    SP_TELEPORT, SP_HEALTH, SP_PURIFY, SP_VOID, SP_METHANE, SP_STEAM, SP_GOLD,
    SP_DYNAMITE, SP_NUKE, SP_TRIPLE, SP_HEAVY, SP_COUNT
};
inline bool is_bomb_spell(SpellId s) { return s == SP_BOMB || s == SP_DYNAMITE || s == SP_NUKE; }
struct SpellDef {
    const char* name; char letter; Color color;
    bool modifier; float mana; float delay;   // delay in seconds added to the cast
    float speed; float damage; float life; float gravity;
};
const SpellDef& spell_def(SpellId id);

struct Wand {
    std::string name = "Wand";
    bool shuffle = false;
    int capacity = 4;
    float mana_max = 120, mana = 120, mana_charge = 40;   // per second
    float cast_delay = 0.18f, recharge = 0.4f;            // seconds
    float spread = 2.0f;                                  // degrees
    std::vector<SpellId> slots;                           // size == capacity
    // runtime
    int next = 0; float delay_t = 0, recharge_t = 0;
    std::vector<int> order;
};

// ----------------------------------------------------------------- effects ----
struct FxParticle {
    Vec2f pos, vel; float r = 1, g = 1, b = 1; float life = 1, max_life = 1; float gravity = 0, drag = 0;
    bool additive = true; bool bounce = false; int size = 1;
};
struct Light { Vec2f pos; float r, g, b; float radius; float life = -1, max_life = 1; };   // life<0: one frame
struct Ring { Vec2f pos; float radius, speed, life, max_life; float r, g, b; };            // shockwave

// -------------------------------------------------------------- projectiles ----
struct Shot {
    SpellId spell = SP_NONE; float speed_mul = 1; float dmg_add = 0; std::vector<Shot> payload;
};
struct Projectile {
    Vec2f pos, vel; Shot shot; float life = 2; bool from_player = true; float fuse = -1; bool stuck = false;
    float damage = 5; float r = 1, g = 1, b = 1; bool alive = true; float gravity = 0;
};

// ------------------------------------------------------------------ enemies ----
enum class EKind : u8 { Blob, Bat, Mage, Zombie };
struct Enemy {
    EKind kind = EKind::Blob;
    std::unique_ptr<Character> body;
    float hp = 30, max_hp = 30; float cd = 0; float anim = 0; int facing = 1; float hurt = 0; float wander = 0;
    bool dead = false; PlayerLook look; int gold = 3;
    bool awake = false;
};

// -------------------------------------------------------------------- game ----
struct GameConfig { int world_w = 1024, world_h = 1536; u32 seed = 1337; int threads = 0; bool headless = false; };

class Game {
public:
    explicit Game(const GameConfig& cfg = {});
    void update(const Input& in);          // one fixed 1/60 s tick
    void render(Canvas& out);              // VIEW_W x VIEW_H
    bool save(const std::string& path);
    bool load(const std::string& path);

    // state ---------------------------------------------------------------------
    GameConfig cfg;
    std::unique_ptr<Simulation> sim;
    std::unique_ptr<PixelBodySystem> bodies;
    std::unique_ptr<Character> player;
    PlayerLook look;
    std::vector<Wand> wands; int cur_wand = 0;
    std::vector<Enemy> enemies;
    std::vector<Projectile> projectiles;
    std::vector<FxParticle> fx;
    std::vector<Light> lights;
    std::vector<Ring> rings;
    Vec2f spawn{0, 0};
    Vec2f cam{0, 0};
    float shake = 0, flash = 0;
    int gold = 0; u64 frame = 0;
    bool customizing = false; int custom_field = 0;
    bool build_mode = false; int build_mat = 0;
    int creative_mat = 1;   // creative build: any material in the registry (wheel steps through all of them)
    // --- Minecraft-style building: 0 off, 1 survival (4x4 blocks, mine + place from inventory), 2 creative (free paint)
    int build_state = 0;
    std::array<int, 256> inv{};                     // pixels of each material in stock
    int mine_cd_ = 0;
    static constexpr int BLOCK = 4;                 // one "block" = 4x4 pixels
    static constexpr int REACH = 64;                // pixels
    bool in_reach(int bx, int by) const;
    int mine_block(int bx, int by);                 // returns pixels collected
    int place_block(int bx, int by, MaterialId m);  // returns pixels placed
    // --- Teardown-style structural integrity: unsupported terrain detaches as rigid bodies
    struct DirtyRect { int x0, y0, x1, y1, ix0, iy0, ix1, iy1; };   // scan window + the damaged area inside it
    std::vector<DirtyRect> dirty_;
    int collapsed_total = 0;                        // chunks that have fallen so far
    void mark_dirty(int cx, int cy, int r);         // something was destroyed here: re-check support
    // Only groups touching the inner rect (the damaged area) are eligible to fall; without one, every loose group in the window is.
    int collapse_scan(int x0, int y0, int x1, int y1, int ix0 = 1, int iy0 = 1, int ix1 = 0, int iy1 = 0);
    bool show_debug = false; bool quit = false;
    float hurt_flash = 0;
    std::string toast; float toast_t = 0;
    Pose pose; float walk_phase = 0;
    // timing for the debug overlay
    float ms_sim = 0, ms_render = 0;

    // helpers used by the cpp files
    void say(const std::string& s) { toast = s; toast_t = 3.0f; }
    void explode_at(Vec2f p, int radius, float power, float damage, float fire, bool from_player);
    void spark_burst(Vec2f p, int n, float speed, float r, float g, float b, float life = 0.5f, float gravity = 200.f);
    void add_light(Vec2f p, float r, float g, float b, float radius, float life = -1);
    bool cast_wand(Wand& w, Vec2f origin, Vec2f dir_unit);
    void fire_shot(const Shot& s, Vec2f pos, Vec2f dir, bool from_player);
    void hurt_enemy(Enemy& e, float dmg, Vec2f knock, bool burn);
    void damage_player(float dmg);
    void spawn_enemy(EKind k, Vec2f feet);
    void respawn();
    Vec2f hand_pos() const;

private:
    void build_world();
    void update_projectiles();
    void update_enemies();
    void update_fx();
    void ambient_fx();   // embers, bubbles, glitter, stain drips
    void collect_gold();
    void make_wands();
    Input prev_;
    Rng rng_{7};
    bool was_in_liquid_ = false;
    Rng fx_rng_{99};   // cosmetic effects only: never consumes gameplay randomness
public:
    // renderer + biome info
    int biome_at(int y) const;
    const char* biome_name(int y) const;
    struct RenderState;
    std::shared_ptr<RenderState> rs_;
};

// materials the build tool can paint
extern const char* const BUILD_MATS[];
constexpr int BUILD_COUNT = 15;

// bitmap font (3x5) used for the HUD
void draw_text(Canvas& c, int x, int y, const std::string& s, Color col, int scale = 1);
int text_width(const std::string& s, int scale = 1);

} // namespace vampphysics::play
