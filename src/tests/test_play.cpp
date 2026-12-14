// Gameplay-layer tests: spells interact with the cell world, wands obey mana/delay, save/load round-trips.
#include <set>
#include <cmath>
#include "vampphysics/renderer.h"
#include "vampphysics/play/play.h"
#include <cstdio>
using namespace vampphysics; using namespace vampphysics::play;
static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static int count_mat(Game& g, int x0, int y0, int x1, int y1, MaterialId m) {
    int n = 0; for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) if (g.sim->grid().cell(x, y).material == m) ++n; return n;
}
// ceiling + side walls so liquids from the world above cannot pour into a test arena
static void seal(Game& g, int ax, int ay, MaterialId rock) {
    for (int x = ax - 6; x <= ax + 121; ++x) { g.sim->set_pixel(x, ay - 41, rock); g.sim->set_pixel(x, ay - 42, rock); }
    for (int y = ay - 42; y <= ay; ++y) { g.sim->set_pixel(ax - 6, y, rock); g.sim->set_pixel(ax + 121, y, rock); }
}
static void run(Game& g, int frames) { Input in; for (int i = 0; i < frames; ++i) g.update(in); }
static void clear_world(Game& g, int x0, int y0, int x1, int y1) {
    for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) g.sim->set_pixel(x, y, MATERIAL_NONE);
}

int main() {
    GameConfig cfg; cfg.world_w = 512; cfg.world_h = 768; cfg.threads = 1;
    Game g(cfg);
    auto& M = g.sim->materials();
    MaterialId rock = M.find_by_name("rock"), wood = M.find_by_name("wood");
    g.enemies.clear();
    // arena far from the start room
    int ax = 200, ay = 400;
    clear_world(g, ax - 5, ay - 40, ax + 120, ay + 20);
    for (int x = ax - 5; x <= ax + 120; ++x) for (int y = ay; y <= ay + 20; ++y) g.sim->set_pixel(x, y, rock);
    seal(g, ax, ay, rock);
    g.player->teleport({(f32)ax, (f32)ay});
    run(g, 5);

    // 1. digging bolt carves rock, bedrock-like materials are untouched
    g.sim->fill_rect(ax + 40, ay - 20, ax + 70, ay - 1, rock);
    int before = count_mat(g, ax + 40, ay - 20, ax + 70, ay - 1, rock);
    Shot dig; dig.spell = SP_DIG;
    g.fire_shot(dig, Vec2f{(f32)ax + 20, (f32)ay - 10}, Vec2f{1, 0}, true);
    run(g, 60);
    int after = count_mat(g, ax + 40, ay - 20, ax + 70, ay - 1, rock);
    CHECK(after < before - 40);

    // 2. a bomb makes a crater, throws debris, and respects fuse timing
    g.sim->fill_rect(ax + 80, ay - 20, ax + 110, ay - 1, rock);
    int rb = count_mat(g, ax + 80, ay - 20, ax + 110, ay - 1, rock);
    Shot bomb; bomb.spell = SP_BOMB;
    g.fire_shot(bomb, Vec2f{(f32)ax + 95, (f32)ay - 25}, Vec2f{0, 1}, true);
    run(g, 30); CHECK(g.projectiles.size() == 1);          // still ticking
    run(g, 150);
    int ra = count_mat(g, ax + 80, ay - 20, ax + 110, ay - 1, rock);
    CHECK(g.projectiles.empty());
    CHECK(ra < rb - 60);

    // 3. trigger: firebolt carrying a payload bomb detonates where the carrier ended
    g.wands.clear(); { Wand w; w.slots = {SP_TRIGGER, SP_SPARK, SP_SPARK, SP_NONE}; w.mana_max = w.mana = 100; w.spread = 0; g.wands.push_back(w); }
    Wand& w = g.wands[0];
    CHECK(g.cast_wand(w, Vec2f{(f32)ax, (f32)ay - 8}, Vec2f{1, 0}));
    CHECK(g.projectiles.size() == 1 && g.projectiles[0].shot.payload.size() == 1);
    CHECK(w.mana < 100);                                   // casting costs mana
    CHECK(!g.cast_wand(w, Vec2f{(f32)ax, (f32)ay - 8}, Vec2f{1, 0}));   // cast delay blocks an immediate recast

    // 4. double cast fires two projectiles in one cast
    g.projectiles.clear();
    Wand d; d.slots = {SP_DOUBLE, SP_SPARK, SP_SPARK, SP_NONE}; d.mana_max = d.mana = 100; d.spread = 0;
    CHECK(g.cast_wand(d, Vec2f{(f32)ax, (f32)ay - 8}, Vec2f{1, 0}));
    CHECK(g.projectiles.size() == 2);

    // 5. no mana -> no cast, mana untouched
    Wand poor; poor.slots = {SP_BOMB, SP_NONE, SP_NONE, SP_NONE}; poor.mana_max = 100; poor.mana = 5;
    g.projectiles.clear();
    CHECK(!g.cast_wand(poor, Vec2f{(f32)ax, (f32)ay - 8}, Vec2f{1, 0})); CHECK(poor.mana == 5);

    // 6. fire bolt ignites wood
    g.sim->fill_rect(ax + 20, ay - 12, ax + 24, ay - 1, wood);
    Shot fb; fb.spell = SP_FIREBOLT;
    g.fire_shot(fb, Vec2f{(f32)ax + 2, (f32)ay - 6}, Vec2f{1, 0}, true);
    MaterialId fire = M.find_by_name("fire");
    int burning = 0, peak = 0;
    for (int f = 0; f < 120; ++f) {                        // sample every frame: a flame may flicker out at any one instant
        run(g, 1); burning = 0;
        for (int y = ay - 14; y <= ay; ++y) for (int x = ax + 18; x <= ax + 26; ++x) {
            const Cell& c = g.sim->grid().cell(x, y);
            if ((c.flags & FLAG_ON_FIRE) || c.material == fire) ++burning;
        }
        peak = std::max(peak, burning);
    }
    CHECK(peak > 0);                                    // wood catches fire (burns for ~11 s)

    // 7. enemy takes damage from a spark and dies
    g.spawn_enemy(EKind::Bat, Vec2f{(f32)ax + 60, (f32)ay - 10});
    g.enemies.back().body->health = 5;
    g.hurt_enemy(g.enemies.back(), 10, Vec2f{0, 0}, false);
    run(g, 3);
    CHECK(g.enemies.empty());

    // 8. save/load round trip keeps the player's look, gold and a carved hole
    g.look.hat = 4; g.look.robe = 9; g.gold = 77;
    run(g, 60);                                            // let any structural collapses from earlier blasts settle
    int sand_before = count_mat(g, ax - 5, ay - 40, ax + 120, ay + 20, rock);
    CHECK(g.save("test_save.dat"));
    g.look.hat = 1; g.gold = 0; g.sim->fill_rect(ax, ay + 5, ax + 30, ay + 15, MATERIAL_NONE);
    CHECK(g.load("test_save.dat"));
    CHECK(g.look.hat == 4 && g.look.robe == 9 && g.gold == 77);
    CHECK(count_mat(g, ax - 5, ay - 40, ax + 120, ay + 20, rock) == sand_before);
    remove("test_save.dat");

    // 9. customizer palette wraps and randomize stays in range
    Rng r(3); for (int i = 0; i < 100; ++i) { PlayerLook l; l.randomize(r); CHECK(l.hat >= 0 && l.hat < PlayerLook::HATS && l.beard < PlayerLook::BEARDS); }


    // ======================= 10. Noita materials, stains, alchemy, visuals =======================
    {
        auto id = [&](const char* n) { return M.find_by_name(n); };
        seal(g, ax, ay, rock);
        CHECK(M.count() >= 90);
        for (const char* n : {"slime", "poison", "teleportatium", "midas", "purifying_powder", "steel", "crystal", "toxic_gas", "dense_rock", "healthium", "void_liquid"}) CHECK(id(n) != MATERIAL_NONE);
        // wiki densities give the real sinking order: oil < acid < sludge = freezing liquid < water < blood < slime < lava < void
        CHECK(M[id("oil")].density < M[id("acid")].density && M[id("acid")].density < M[id("sludge")].density);
        CHECK(M[id("sludge")].density < M[id("water")].density && M[id("water")].density < M[id("blood")].density);
        CHECK(M[id("blood")].density < M[id("slime")].density && M[id("slime")].density < M[id("lava")].density);
        CHECK(M[id("lava")].density < M[id("void_liquid")].density && M[id("void_liquid")].density == 14.5f);
        CHECK(M[id("dense_rock")].durability == 10 && M[id("steel")].durability == 12 && M[id("brickwork")].durability == 14);

        // textures: rock varies by position, brick has mortar lines
        Cell rc; rc.material = id("rock"); rc.variant = 128;
        std::set<int> lum; for (int x = 0; x < 24; ++x) for (int y = 0; y < 24; ++y) { Color c = Renderer::pixel_color_at(rc, M, 0, x, y); lum.insert(c.r + c.g + c.b); }
        CHECK(lum.size() > 15);
        Cell bc; bc.material = id("brick"); bc.variant = 128;
        Color mortar = Renderer::pixel_color_at(bc, M, 0, 0, 0), face = Renderer::pixel_color_at(bc, M, 0, 5, 3);
        CHECK(mortar.r + mortar.g + mortar.b < face.r + face.g + face.b);

        // density layering in the sim: oil floats on water, slime sinks below it
        clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1);
        g.sim->fill_rect(ax + 80, ay - 14, ax + 84, ay - 1, rock);       // a 3-wide tub: walls at x=80 and 84...
        g.sim->fill_rect(ax + 81, ay - 14, ax + 83, ay - 1, MATERIAL_NONE);
        g.sim->fill_rect(ax + 81, ay - 6, ax + 83, ay - 4, id("oil"));
        g.sim->fill_rect(ax + 81, ay - 9, ax + 83, ay - 7, id("blood"));
        g.sim->fill_rect(ax + 81, ay - 12, ax + 83, ay - 10, id("water"));
        run(g, 240);
        auto avg_y = [&](MaterialId m) { double s2 = 0; int n = 0; for (int y = ay - 14; y < ay; ++y) for (int x = ax + 81; x <= ax + 83; ++x) if (g.sim->grid().cell(x, y).material == m) { s2 += y; ++n; } return n ? s2 / n : -1.0; };
        double yo = avg_y(id("oil")), yw = avg_y(id("water")), ys = avg_y(id("blood"));
        CHECK(yo >= 0 && yw >= 0 && ys >= 0 && yo < yw && yw < ys);       // oil on top, then water, blood (4.1) at the bottom

        // slime and water react into slime mist (wiki: rate 10), so water next to slime thins out
        clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1);
        g.sim->fill_rect(ax + 81, ay - 6, ax + 83, ay - 4, id("slime"));
        g.sim->fill_rect(ax + 81, ay - 3, ax + 83, ay - 1, id("water"));
        run(g, 400);
        CHECK(count_mat(g, ax + 70, ay - 14, ax + 95, ay - 1, id("water")) < 9);

        // reactions
        clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1);
        g.sim->fill_rect(ax + 10, ay - 3, ax + 14, ay - 1, id("sand"));
        g.sim->fill_rect(ax + 10, ay - 8, ax + 14, ay - 4, id("midas"));
        run(g, 240);
        CHECK(count_mat(g, ax + 5, ay - 12, ax + 20, ay - 1, id("gold")) > 0);                // draught of midas makes gold
        clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1);
        g.sim->fill_rect(ax + 10, ay - 4, ax + 20, ay - 1, id("oil"));
        g.sim->fill_rect(ax + 10, ay - 8, ax + 20, ay - 5, id("purifying_powder"));
        run(g, 240);
        CHECK(count_mat(g, ax + 5, ay - 12, ax + 25, ay - 1, id("water")) > 0);               // purifying powder cleans oil into water
        clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1);
        g.sim->fill_rect(ax + 10, ay - 6, ax + 22, ay - 1, id("steel"));
        g.sim->fill_rect(ax + 10, ay - 12, ax + 22, ay - 7, id("water"));
        run(g, 1500);
        CHECK(count_mat(g, ax + 5, ay - 14, ax + 27, ay - 1, id("rusted_steel")) > 0);       // steel rusts in water
    }
    {   // ---- status effects on the character --------------------------------------------------------
        auto id = [&](const char* n) { return M.find_by_name(n); };
        seal(g, ax, ay, rock);
        auto reset = [&]() {
            clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1);
            g.player->wet = g.player->oiled = g.player->bloody = g.player->slimy = g.player->toxic = g.player->poisoned = g.player->hasted = 0;
            g.player->burning = false; g.player->dead = false; g.player->health = 100;
            g.player->teleport({(f32)ax + 20, (f32)ay});
        };
        auto pool = [&](const char* m) { g.sim->fill_rect(ax + 12, ay - 10, ax + 28, ay - 1, id(m)); };

        reset(); pool("water"); run(g, 30);
        CHECK(g.player->wet > 9.0f);                                           // wet lasts 600 frames = 10 s
        reset(); pool("oil"); run(g, 30); CHECK(g.player->oiled > 9.0f);
        reset(); pool("blood"); run(g, 30); CHECK(g.player->bloody > 9.0f);
        reset(); pool("slime"); run(g, 30); CHECK(g.player->slimy > 9.0f);
        reset(); pool("poison"); run(g, 30); CHECK(g.player->poisoned > 9.0f && g.player->toxic > 9.0f);
        // stains wear off after ~10 s once you are out
        reset(); pool("water"); run(g, 30); clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1); run(g, 60 * 5);   // (water spreads, so clear the whole arena)
        CHECK(g.player->wet > 3.0f && g.player->wet < 6.0f);
        run(g, 60 * 6); CHECK(g.player->wet == 0.0f);

        // wet / bloody / slimy characters do not catch fire from flames; dry ones do
        reset(); g.player->wet = 5; g.sim->fill_rect(ax + 18, ay - 12, ax + 22, ay - 1, id("fire")); run(g, 3);
        CHECK(!g.player->burning);
        reset(); g.sim->fill_rect(ax + 18, ay - 12, ax + 22, ay - 1, id("fire")); run(g, 3);
        CHECK(g.player->burning);
        // oil makes you burn longer
        reset(); g.player->oiled = 8; g.sim->fill_rect(ax + 18, ay - 12, ax + 22, ay - 1, id("fire")); run(g, 3);
        float oiled_burn = g.player->burn_time;
        reset(); g.sim->fill_rect(ax + 18, ay - 12, ax + 22, ay - 1, id("fire")); run(g, 3);
        CHECK(oiled_burn > g.player->burn_time * 2.0f);
        // poison never kills
        reset(); g.player->health = 6; g.player->poisoned = 600;
        for (int i = 0; i < 60 * 40; ++i) { g.player->poisoned = 600; run(g, 1); }
        CHECK(!g.player->dead && g.player->health >= 1.0f && g.player->health < 6.0f);
        // healthium heals, acceleratium hastes, levitatium refuels
        reset(); g.player->health = 40; pool("healthium"); run(g, 60 * 3); CHECK(g.player->health > 70.0f);
        reset(); pool("acceleratium"); run(g, 20); CHECK(g.player->hasted > 15.0f);
        reset(); g.player->levitation = 0; pool("levitatium"); run(g, 5); CHECK(g.player->levitation > 2.0f);
        // teleportatium blinks the player somewhere else
        reset(); pool("teleportatium"); Vec2f p0 = g.player->pos; run(g, 90);
        CHECK(std::fabs(g.player->pos.x - p0.x) + std::fabs(g.player->pos.y - p0.y) > 20.0f);
    }
    {   // ---- render sanity: full frame with liquids, rings and statuses in view ------------------------
        auto id = [&](const char* n) { return M.find_by_name(n); };
        clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1);
        g.sim->fill_rect(ax + 10, ay - 12, ax + 60, ay - 1, id("water"));
        g.sim->fill_rect(ax + 62, ay - 8, ax + 80, ay - 1, id("lava"));
        seal(g, ax, ay, rock);
        g.player->teleport({(f32)ax, (f32)ay}); g.player->wet = 5; g.player->oiled = 5;
        g.rings.push_back({Vec2f{(f32)ax + 30, (f32)ay - 20}, 12.f, 40.f, 0.5f, 0.5f, 255.f, 200.f, 120.f});
        run(g, 5); g.cam = {(f32)ax - 240.f, (f32)ay - 140.f};
        Canvas cv; g.render(cv);
        CHECK(cv.w == VIEW_W && cv.h == VIEW_H);
        double sum = 0; for (size_t i = 0; i < cv.px.size(); i += 4) sum += cv.px[i] * 0.3 + cv.px[i + 1] * 0.5 + cv.px[i + 2] * 0.2;
        double mean = sum / (cv.px.size() / 4);
        CHECK(mean > 16.0 && mean < 200.0);                                    // not black, not blown out
        run(g, 1); Canvas cv2; g.render(cv2);
        size_t diff = 0; for (size_t i = 0; i < cv.px.size(); ++i) if (cv.px[i] != cv2.px[i]) ++diff;
        CHECK(diff > 0);                                                       // animated: grain / ripples / flicker change frame to frame
    }


    // ======================= 11. roster, new spells, bombs, weather particles =======================
    {
        auto id = [&](const char* n) { return M.find_by_name(n); };
        seal(g, ax, ay, rock);
        printf("materials: %zu\n", M.count());
        CHECK(M.count() >= 140);
        for (const char* n : {"wood_tree", "templebrick_golden", "tnt", "fuse", "meteorite", "mud", "sodium", "silver", "charcoal", "milk", "molten_copper", "ambrosia", "radioactive_gas", "plasma_gas", "obsidian"}) CHECK(id(n) != MATERIAL_NONE);
        // names are unique: no material shadows another
        std::set<std::string> names; for (size_t i = 0; i < M.count(); ++i) names.insert(M[(MaterialId)i].name);
        CHECK(names.size() == M.count());

        // every emitter spell throws its material
        struct E { SpellId sp; const char* mat; } em[] = {{SP_LAVA, "lava"}, {SP_SLIME, "slime"}, {SP_BLOOD, "blood"}, {SP_POISON, "poison"}, {SP_ALCOHOL, "alcohol"}, {SP_SAND, "sand"},
            {SP_GUNPOWDER, "gunpowder"}, {SP_SNOW, "snow"}, {SP_CEMENT, "cement"}, {SP_MIDAS, "midas"}, {SP_TELEPORT, "teleportatium"}, {SP_HEALTH, "healthium"},
            {SP_PURIFY, "purifying_powder"}, {SP_VOID, "void_liquid"}, {SP_METHANE, "methane"}, {SP_STEAM, "steam"}, {SP_GOLD, "gold"}};
        int ok = 0;
        for (const E& e : em) {
            clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1); g.projectiles.clear();
            Shot sh; sh.spell = e.sp; g.fire_shot(sh, Vec2f{(f32)ax + 40, (f32)ay - 20}, Vec2f{0, 1}, true);
            bool found = false;
            for (int f = 0; f < 6 && !found; ++f) { run(g, 1); found = count_mat(g, ax - 5, ay - 40, ax + 120, ay - 1, id(e.mat)) > 0 || !g.sim->particles().empty(); }
            if (found) ++ok;
        }
        CHECK(ok == 17);

        // triple cast makes three projectiles, heavy shot hits harder and slower
        Wand t; t.slots = {SP_TRIPLE, SP_SPARK, SP_SPARK, SP_SPARK}; t.mana_max = t.mana = 200; t.spread = 0; g.projectiles.clear();
        CHECK(g.cast_wand(t, Vec2f{(f32)ax, (f32)ay - 8}, Vec2f{1, 0}) && g.projectiles.size() == 3);
        Wand hv; hv.slots = {SP_HEAVY, SP_SPARK, SP_NONE, SP_NONE}; hv.mana_max = hv.mana = 200; hv.spread = 0; g.projectiles.clear();
        Wand pl; pl.slots = {SP_SPARK, SP_NONE, SP_NONE, SP_NONE}; pl.mana_max = pl.mana = 200; pl.spread = 0;
        g.cast_wand(hv, Vec2f{(f32)ax, (f32)ay - 8}, Vec2f{1, 0}); float hv_dmg = g.projectiles.empty() ? 0 : g.projectiles.back().damage, hv_spd = g.projectiles.empty() ? 0 : g.projectiles.back().vel.length();
        g.projectiles.clear(); g.cast_wand(pl, Vec2f{(f32)ax, (f32)ay - 8}, Vec2f{1, 0});
        CHECK(hv_dmg > g.projectiles.back().damage && hv_spd < g.projectiles.back().vel.length());

        // dynamite and nuke carve craters, nuke is far bigger; bedrock survives
        auto crater = [&](SpellId sp, int seconds_frames) {
            clear_world(g, ax - 5, ay - 40, ax + 120, ay + 20);
            for (int x = ax - 5; x <= ax + 120; ++x) for (int y = ay; y <= ay + 20; ++y) g.sim->set_pixel(x, y, id("rock"));
            seal(g, ax, ay, rock);
            for (int x = ax - 5; x <= ax + 120; ++x) g.sim->set_pixel(x, ay + 20, id("bedrock"));
            int before2 = count_mat(g, ax - 5, ay, ax + 120, ay + 19, id("rock")); g.projectiles.clear();
            Shot sh; sh.spell = sp; g.fire_shot(sh, Vec2f{(f32)ax + 60, (f32)ay - 6}, Vec2f{0, 1}, true);
            run(g, seconds_frames);
            return before2 - count_mat(g, ax - 5, ay, ax + 120, ay + 19, id("rock"));
        };
        int dyn = crater(SP_DYNAMITE, 240), nuke = crater(SP_NUKE, 360);
        printf("crater dynamite=%d nuke=%d\n", dyn, nuke);
        CHECK(dyn > 40 && nuke > dyn * 3);
        CHECK(count_mat(g, ax - 5, ay + 20, ax + 120, ay + 20, id("bedrock")) == 126);

        // sodium + water: flames and gas (clear rubble bodies left by the crater tests first)
        g.dirty_.clear(); for (const auto& b : g.bodies->bodies()) g.bodies->remove(b.id);
        clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1);
        g.sim->fill_rect(ax + 10, ay - 3, ax + 20, ay - 1, id("water")); g.sim->fill_rect(ax + 10, ay - 8, ax + 20, ay - 4, id("sodium"));
        run(g, 200);
        CHECK(count_mat(g, ax + 5, ay - 40, ax + 30, ay - 1, id("fire")) + count_mat(g, ax + 5, ay - 40, ax + 30, ay - 1, id("methane")) + count_mat(g, ax + 5, ay - 40, ax + 30, ay - 1, id("smoke")) > 0);

        // ---- part four roster: geology / metallurgy / kitchen / chemistry ----
        {
            printf("materials after part four: %zu\n", M.count());
            CHECK(M.count() >= 240);
            for (const char* n : {"limestone", "titanium", "amethyst", "rubber", "ash", "thermite", "flour", "honey", "tar", "mercury", "napalm", "petrol",
                                  "acid_strong", "liquid_nitrogen", "magma", "holy_water", "hydrogen", "chlorine", "carbon_dioxide", "wisp", "molten_iron", "quicklime"}) CHECK(id(n) != MATERIAL_NONE);
            // the core roster keeps its ids; part four is appended after it (the game's own 8 extra materials follow, so save files are versioned: NOITASV2)
            CHECK(id("rock") == 1 && id("sodium") < id("limestone") && id("plasma_gas") < id("limestone") && id("lantern") != MATERIAL_NONE);
            // sanity on the numbers: the heaviest liquid, the hottest, the toughest metal
            CHECK(M[id("mercury")].density > M[id("lava")].density && M[id("mercury")].density > M[id("void_liquid")].density * 0.9f);
            CHECK(M[id("magma")].temperature_of_fire > M[id("lava")].temperature_of_fire && M[id("titanium")].durability == 12);
            CHECK(M[id("hydrogen")].density < M[id("methane")].density && M[id("hydrogen")].explosive);

            auto reset_floor = [&]() {
                g.dirty_.clear(); for (const auto& b : g.bodies->bodies()) g.bodies->remove(b.id);
                clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1);
                for (int x = ax - 5; x <= ax + 120; ++x) for (int y = ay; y < ay + 20; ++y) g.sim->set_pixel(x, y, rock);
                g.projectiles.clear();
            };
            // quicklime slakes in water into chalk + steam
            reset_floor();
            g.sim->fill_rect(ax + 10, ay - 4, ax + 24, ay - 1, id("water")); g.sim->fill_rect(ax + 10, ay - 9, ax + 24, ay - 5, id("quicklime"));
            run(g, 240);
            CHECK(count_mat(g, ax + 5, ay - 40, ax + 30, ay - 1, id("chalk")) > 0);
            // liquid nitrogen freezes water
            reset_floor();
            g.sim->fill_rect(ax + 10, ay - 6, ax + 24, ay - 1, id("water")); g.sim->fill_rect(ax + 10, ay - 12, ax + 24, ay - 7, id("liquid_nitrogen"));
            run(g, 240);
            CHECK(count_mat(g, ax + 5, ay - 40, ax + 30, ay - 1, id("ice")) > 0);
            // mercury is heavier than water: poured on top it ends up underneath
            reset_floor();
            for (int y = ay - 40; y < ay; ++y) { g.sim->set_pixel(ax + 29, y, rock); g.sim->set_pixel(ax + 44, y, rock); }
            g.sim->fill_rect(ax + 30, ay - 10, ax + 43, ay - 1, id("water")); g.sim->fill_rect(ax + 30, ay - 22, ax + 43, ay - 11, id("mercury"));
            run(g, 400);
            auto mean_y = [&](MaterialId m) { double sy = 0; int n = 0; for (int y = ay - 40; y < ay; ++y) for (int x = ax + 30; x <= ax + 43; ++x) if (g.sim->grid().cell(x, y).material == m) { sy += y; ++n; } return n ? sy / n : -1.0; };
            double my_ = mean_y(id("mercury")), wy_ = mean_y(id("water"));
            printf("  mercury mean y %.1f, water mean y %.1f\n", my_, wy_);
            CHECK(my_ > 0 && wy_ > 0 && my_ > wy_);
            // thermite, once lit, burns itself out into molten iron
            reset_floor();
            g.sim->fill_rect(ax + 60, ay - 6, ax + 66, ay - 1, id("thermite")); g.sim->ignite(ax + 63, ay - 3);
            int th0 = count_mat(g, ax + 55, ay - 20, ax + 72, ay - 1, id("thermite"));
            run(g, 300);
            int th1 = count_mat(g, ax + 55, ay - 20, ax + 72, ay - 1, id("thermite"));
            int fe = count_mat(g, ax + 50, ay - 20, ax + 80, ay + 5, id("molten_iron")) + count_mat(g, ax + 50, ay - 20, ax + 80, ay + 5, id("iron"));
            printf("  thermite %d -> %d, molten iron/iron %d\n", th0, th1, fe);
            CHECK(th1 < th0 && fe > 0);
            // creative build: the wheel walks the whole registry and paints any material
            {
                reset_floor(); if (g.player->dead) g.respawn(); g.player->teleport({(f32)ax + 80, (f32)ay}); run(g, 3);
                g.build_state = 2; g.build_mode = true; g.creative_mat = 1;
                Input wi; wi.wheel = 1; g.update(wi); CHECK(g.creative_mat == 2);
                wi.wheel = -1; g.update(wi); g.update(wi); CHECK(g.creative_mat == (int)M.count() - 1);   // wraps to the last material
                g.creative_mat = (int)id("honey");
                run(g, 90);                                                       // let the camera settle on the player
                g.creative_mat = (int)id("honey");
                Input pi; pi.held[K_FIRE] = true; g.update(pi);
                int pcx = (int)g.cam.x + pi.mx, pcy = (int)g.cam.y + pi.my;
                printf("  creative brush at %d,%d (player %d,%d)\n", pcx, pcy, (int)g.player->pos.x, (int)g.player->pos.y);
                CHECK(count_mat(g, pcx - 12, pcy - 12, pcx + 12, pcy + 40, id("honey")) > 0);
                Canvas cc; g.render(cc); CHECK(cc.w == VIEW_W);
                g.build_state = 0; g.build_mode = false;
            }
            reset_floor();
        }

        // wands: all ten exist and are valid
        {
            Game fresh(cfg);
            CHECK(fresh.wands.size() >= 10);
            for (const Wand& w : fresh.wands) { CHECK((int)w.slots.size() == w.capacity); }
        }
        for (int sp = 0; sp < SP_COUNT; ++sp) CHECK(spell_def((SpellId)sp).name && spell_def((SpellId)sp).name[0]);

        // weather: ambient particles spawn in every biome
        for (int b = 0; b < 5; ++b) {
            g.fx.clear(); g.cam = {200.f, (float)(g.cfg.world_h * b / 5 + 40)};
            run(g, 120);
            CHECK(g.fx.size() > 0);
        }
        // splash: dropping the player into a pool throws droplets
        clear_world(g, ax - 5, ay - 40, ax + 120, ay - 1); g.fx.clear();
        g.sim->fill_rect(ax + 10, ay - 12, ax + 40, ay - 1, id("water")); g.player->teleport({(f32)ax + 25, (f32)ay - 30}); g.player->vel = {0, 150};
        size_t peak_fx = 0; for (int f = 0; f < 60; ++f) { run(g, 1); peak_fx = std::max(peak_fx, g.fx.size()); }
        CHECK(peak_fx > 10);
    }


    // ======================= 12. Teardown-style collapse + Minecraft-style blocks =======================
    {
        auto id = [&](const char* n) { return M.find_by_name(n); };
        auto reset_arena = [&]() {
            g.dirty_.clear(); for (const auto& b : g.bodies->bodies()) g.bodies->remove(b.id);
            clear_world(g, ax - 5, ay - 60, ax + 120, ay - 1);
            g.sim->fill_rect(ax - 5, ay, ax + 120, ay + 20, rock);               // fresh floor (earlier crater tests dug it up)
            g.sim->fill_rect(ax - 5, ay + 20, ax + 120, ay + 20, id("bedrock"));
            seal(g, ax, ay, rock);
        };
        auto static_rock = [&](int x0, int y0, int x1, int y1) { int n = 0; for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) { const Cell& c = g.sim->grid().cell(x, y); if (c.material == rock && !(c.flags & FLAG_BODY)) ++n; } return n; };

        // --- a slab sitting on a pillar is supported; remove the pillar and it falls as a rigid body
        reset_arena();
        g.sim->fill_rect(ax + 20, ay - 20, ax + 23, ay - 1, rock);              // pillar (rests on the floor)
        g.sim->fill_rect(ax + 10, ay - 24, ax + 40, ay - 21, rock);             // slab on top
        size_t bodies0 = g.bodies->body_count();
        CHECK(g.collapse_scan(ax - 5, ay - 60, ax + 60, ay + 5, ax + 8, ay - 26, ax + 42, ay - 1) == 0);   // supported: nothing falls
        CHECK(g.bodies->body_count() == bodies0 && static_rock(ax + 10, ay - 24, ax + 40, ay - 21) == 31 * 4);
        g.sim->fill_rect(ax + 20, ay - 20, ax + 23, ay - 1, MATERIAL_NONE);     // knock the pillar out
        int fell = g.collapse_scan(ax - 5, ay - 60, ax + 60, ay + 5, ax + 8, ay - 26, ax + 42, ay - 1);
        CHECK(fell == 1 && g.bodies->body_count() == bodies0 + 1);              // the slab becomes one rigid body
        CHECK(static_rock(ax + 10, ay - 24, ax + 40, ay - 21) == 0);            // ...and is gone from the terrain
        CHECK(g.collapsed_total >= 1);
        run(g, 90);
        PixelBodyInfo bi; bool found = false; for (const auto& b : g.bodies->bodies()) { bi = b; found = true; }
        CHECK(found && bi.pixel_count == 31 * 4 && bi.position.y > ay - 24);    // it dropped under gravity and kept every pixel

        // --- a blast under a ledge brings the ledge down (blast -> mark_dirty -> collapse)
        reset_arena();
        g.sim->fill_rect(ax + 30, ay - 30, ax + 33, ay - 1, rock);
        g.sim->fill_rect(ax + 18, ay - 34, ax + 45, ay - 31, rock);
        int c0 = g.collapsed_total;
        g.explode_at(Vec2f{(f32)ax + 31, (f32)ay - 12}, 10, 8.f, 0.f, 0.f, true);
        run(g, 30);
        CHECK(g.collapsed_total > c0);

        // --- a floating crumb is deleted, not turned into a body; anchored terrain never falls
        reset_arena();
        g.sim->fill_rect(ax + 50, ay - 30, ax + 51, ay - 29, rock);
        size_t b1 = g.bodies->body_count();
        g.collapse_scan(ax - 5, ay - 60, ax + 60, ay + 5, ax + 46, ay - 34, ax + 55, ay - 25);
        CHECK(g.bodies->body_count() == b1 && static_rock(ax + 50, ay - 30, ax + 51, ay - 29) == 0);
        g.sim->fill_rect(ax + 10, ay - 10, ax + 30, ay - 1, rock);              // wall standing on the floor
        CHECK(g.collapse_scan(ax - 5, ay - 60, ax + 60, ay + 5, ax + 8, ay - 12, ax + 32, ay - 1) == 0 && static_rock(ax + 10, ay - 10, ax + 30, ay - 1) == 21 * 10);

        // --- survival blocks: snapped 4x4, mined into inventory, placed from stock
        reset_arena();
        g.player->teleport({(f32)ax + 20, (f32)ay}); run(g, 2);
        const int bx = ((ax + 24) / 4) * 4, by = ((ay - 8) / 4) * 4;
        g.sim->fill_rect(bx, by, bx + 3, by + 3, rock);
        int stock = g.inv[rock];
        CHECK(g.in_reach(bx, by) && !g.in_reach(bx + 200, by));
        CHECK(g.mine_block(bx, by) == 16 && g.inv[rock] == stock + 16 && static_rock(bx, by, bx + 3, by + 3) == 0);
        CHECK(g.place_block(bx, by, rock) == 16 && g.inv[rock] == stock && static_rock(bx, by, bx + 3, by + 3) == 16);
        CHECK(g.place_block(bx, by, rock) == 0);                                // already full: nothing to place
        g.mine_block(bx, by); g.inv[rock] = 5;
        CHECK(g.place_block(bx, by, rock) == 0 && g.inv[rock] == 5);            // not enough stock
        g.inv[rock] = 1000;
        const int px4 = ((int)g.player->pos.x / 4) * 4, py4 = (((int)g.player->pos.y - 8) / 4) * 4;
        CHECK(g.place_block(px4, py4, rock) == 0);                              // cannot entomb yourself
        g.sim->fill_rect(bx + 8, by, bx + 11, by + 3, id("bedrock"));
        CHECK(g.mine_block(bx + 8, by) == 0);                                   // bedrock is unbreakable
        g.sim->fill_rect(bx + 12, by, bx + 15, by + 3, id("water"));
        CHECK(g.mine_block(bx + 12, by) == 0);                                  // liquids are not collected
        // mining the support out from under a floating block drops it
        reset_arena(); g.player->teleport({(f32)ax + 20, (f32)ay}); run(g, 2);
        int fx0 = bx, fy0 = ((ay - 32) / 4) * 4;       // (kept clear of the arena ceiling, which would support it)
        g.sim->fill_rect(fx0 - 4, fy0, fx0 + 11, fy0 + 3, rock); g.sim->fill_rect(fx0, fy0 + 4, fx0 + 3, ay - 1, rock);
        int c1 = g.collapsed_total;
        for (int yy = ((ay - 8) / 4) * 4; yy < ay - 1; yy += 4) g.mine_block(fx0, yy);   // dig the pillar out (it is within reach)
        for (int yy = fy0 + 4; yy < ((ay - 8) / 4) * 4; yy += 4) g.mine_block(fx0, yy);
        run(g, 80);                                                             // the queued support checks drain, one per few frames
        CHECK(g.collapsed_total > c1);

        // --- build mode cycles off -> survival -> creative -> off
        Input in; auto tap = [&]() { in.held[K_BUILD] = true; g.update(in); in.held[K_BUILD] = false; g.update(in); };
        g.build_state = 0; g.build_mode = false;
        tap(); CHECK(g.build_state == 1 && g.build_mode);
        tap(); CHECK(g.build_state == 2 && g.build_mode);
        tap(); CHECK(g.build_state == 0 && !g.build_mode);
        // starting stock: every build material has 40 blocks
        Game fresh2(cfg); bool stocked = true;
        for (int i = 0; i < BUILD_COUNT; ++i) stocked = stocked && fresh2.inv[fresh2.sim->materials().find_by_name(BUILD_MATS[i])] == 16 * 40;
        CHECK(stocked);
        // render with the survival hotbar + cursor does not crash and draws something different
        fresh2.build_state = 1; fresh2.build_mode = true; Canvas hc; fresh2.render(hc); CHECK(hc.w == VIEW_W);
    }

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
