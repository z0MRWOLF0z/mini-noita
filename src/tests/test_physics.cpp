// Physics regression tests for the Noita-style simulation core.
// These check *behaviour* (what the world does), not just that code runs.
#include "vampphysics/simulation.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <string>

using namespace vampphysics;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    printf("  FAIL %s:%d  %s   [%s]\n", __FILE__, __LINE__, msg, #cond); } } while (0)

static void run(Simulation& s, int frames) { for (int i = 0; i < frames; ++i) s.advance(); }

static int count_mat(const Simulation& s, MaterialId m) {
    int n = 0;
    for (const Cell& c : s.grid().current_buffer()) if (c.material == m) ++n;
    return n;
}

static u64 hash_grid(const Simulation& s) {
    u64 h = 1469598103934665603ull;
    for (const Cell& c : s.grid().current_buffer()) {
        h ^= c.material; h *= 1099511628211ull;
        h ^= c.flags;    h *= 1099511628211ull;
        h ^= c.hp;       h *= 1099511628211ull;
        h ^= (u8)c.vx;   h *= 1099511628211ull;
        h ^= (u8)c.vy;   h *= 1099511628211ull;
    }
    return h;
}

static void hollow_box(Simulation& s, int x0, int y0, int x1, int y1, MaterialId wall, int thick = 3) {
    for (int t = 0; t < thick; ++t) {
        s.fill_rect(x0 + t, y0 + t, x1 - t, y0 + t, wall);
        s.fill_rect(x0 + t, y1 - t, x1 - t, y1 - t, wall);
        s.fill_rect(x0 + t, y0 + t, x0 + t, y1 - t, wall);
        s.fill_rect(x1 - t, y0 + t, x1 - t, y1 - t, wall);
    }
}

static MaterialId id(Simulation& s, const char* n) { return s.materials().find_by_name(n); }

// mean y of a material (bigger = lower on screen)
static double mean_y(const Simulation& s, MaterialId m) {
    double sum = 0; int n = 0;
    for (int y = 0; y < s.grid().height(); ++y)
        for (int x = 0; x < s.grid().width(); ++x)
            if (s.grid().cell(x, y).material == m) { sum += y; ++n; }
    return n ? sum / n : -1;
}

// ---------------------------------------------------------------------------
static void test_mass_and_containment() {
    printf("[mass conservation + containment]\n");
    Simulation s(128, 96);
    MaterialId brick = id(s, "brickwork"), sand = id(s, "sand"), water = id(s, "water"), oil = id(s, "oil");
    hollow_box(s, 10, 10, 117, 85, brick);
    Rng r(7);
    int ns = 0, nw = 0, no = 0;
    for (int y = 15; y < 50; ++y)
        for (int x = 15; x < 112; ++x) {
            int k = (int)r.below(10);
            if (k == 0) { s.set_pixel(x, y, sand); ++ns; }
            else if (k == 1) { s.set_pixel(x, y, water); ++nw; }
            else if (k == 2) { s.set_pixel(x, y, oil); ++no; }
        }
    run(s, 900);
    CHECK(count_mat(s, sand) == ns, "sand count conserved");
    CHECK(count_mat(s, water) == nw, "water count conserved");
    CHECK(count_mat(s, oil) == no, "oil count conserved");
    // nothing leaked outside the box
    int leaked = 0;
    for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 128; ++x) {
            bool inside = x >= 13 && x <= 114 && y >= 13 && y <= 82;
            bool wall = !inside && x >= 10 && x <= 117 && y >= 10 && y <= 85;
            if (!inside && !wall && s.grid().cell(x, y).material != 0) ++leaked;
        }
    CHECK(leaked == 0, "no pixel escapes a closed container");
}

static void test_density_layers() {
    printf("[density layering]\n");
    Simulation s(100, 80);
    MaterialId brick = id(s, "brickwork"), sand = id(s, "sand"), water = id(s, "water"), oil = id(s, "oil"), acid = id(s, "acid");
    hollow_box(s, 10, 10, 89, 74, brick);
    Rng r(3);
    for (int y = 20; y < 50; ++y)
        for (int x = 14; x < 86; ++x) {
            int k = (int)r.below(8);
            MaterialId m = k < 2 ? sand : k < 4 ? water : k < 6 ? oil : acid;
            if (k < 6 || r.chance(0.5f)) s.set_pixel(x, y, m);
        }
    // acid would eat the sand: remove it from this test
    for (int y = 0; y < 80; ++y) for (int x = 0; x < 100; ++x) if (s.grid().cell(x, y).material == acid) s.set_pixel(x, y, water);
    run(s, 1500);
    double ys = mean_y(s, sand), yw = mean_y(s, water), yo = mean_y(s, oil);
    printf("  mean y: sand %.1f  water %.1f  oil %.1f\n", ys, yw, yo);
    CHECK(ys > yw, "sand (6.0) sinks below water (4.0)");
    CHECK(yw > yo, "water (4.0) sinks below oil (1.0)");
    // oil sits above ALL water: no water pixel above the oil's lowest pixel by more than noise
    int water_above_oil = 0, oil_min_y = 999, oil_max_y = 0;
    for (int y = 0; y < 80; ++y) for (int x = 0; x < 100; ++x) {
        if (s.grid().cell(x, y).material == oil) { oil_min_y = std::min(oil_min_y, y); oil_max_y = std::max(oil_max_y, y); }
    }
    for (int y = 0; y < 80; ++y) for (int x = 0; x < 100; ++x)
        if (s.grid().cell(x, y).material == water && y < oil_max_y - 3) ++water_above_oil;
    CHECK(water_above_oil < 20, "oil floats on top of water");
}

static void test_sand_pile() {
    printf("[powder pile / angle of repose]\n");
    Simulation s(160, 100);
    s.fill_rect(0, 96, 159, 99, id(s, "rock"));
    MaterialId sand = id(s, "sand");
    for (int f = 0; f < 1500; ++f) { s.set_pixel(80, 5, sand); s.advance(); }
    run(s, 300);
    int top = 99, left = 159, right = 0;
    for (int y = 0; y < 96; ++y) for (int x = 0; x < 160; ++x)
        if (s.grid().cell(x, y).material == sand) { top = std::min(top, y); left = std::min(left, x); right = std::max(right, x); }
    int height = 96 - top, width = right - left + 1;
    printf("  pile: height %d width %d  (45 deg => width ~ 2*height)\n", height, width);
    double ratio = (double)width / (2.0 * height);
    CHECK(ratio > 0.85 && ratio < 1.25, "pile slope is ~45 degrees");
    CHECK(std::abs((left + right) / 2 - 80) <= 3, "pile is centred under the source");
}

static void test_water_levels() {
    printf("[liquid levelling]\n");
    Simulation s(120, 80);
    MaterialId brick = id(s, "brickwork"), water = id(s, "water");
    hollow_box(s, 10, 30, 109, 74, brick);
    // all water starts as a tall narrow column on the left
    s.fill_rect(13, 33, 22, 71, water);
    int nw = count_mat(s, water);
    run(s, 1200);
    int mn = 999, mx = 0;
    for (int x = 13; x <= 106; ++x) {
        int top = -1;
        for (int y = 33; y < 72; ++y) if (s.grid().cell(x, y).material == water) { top = y; break; }
        if (top < 0) continue;
        mn = std::min(mn, top); mx = std::max(mx, top);
    }
    printf("  surface rows: %d..%d (%d px of water)\n", mn, mx, nw);
    CHECK(mx - mn <= 3, "water finds its own level across the container");
    CHECK(count_mat(s, water) == nw, "no water lost while levelling");
}

static void test_no_tunnelling() {
    printf("[no tunnelling through thin walls]\n");
    Simulation s(80, 120);
    MaterialId rock = id(s, "brickwork"), sand = id(s, "sand"), water = id(s, "water");
    s.fill_rect(0, 100, 79, 100, rock);   // ONE pixel thick floor
    s.fill_rect(20, 0, 59, 40, sand);
    s.fill_rect(5, 0, 15, 40, water);
    run(s, 800);
    int below = 0;
    for (int y = 101; y < 120; ++y) for (int x = 0; x < 80; ++x) if (s.grid().cell(x, y).material != 0) ++below;
    CHECK(below == 0, "fast-falling pixels never pass a 1px floor");
    // diagonal rock line must hold water too (no squeezing between diagonal solids)
    Simulation d(60, 60);
    for (int i = 0; i < 50; ++i) d.set_pixel(5 + i, 20 + i / 1, id(d, "brickwork"));
    d.fill_rect(20, 0, 30, 10, id(d, "water"));
    run(d, 600);
    int through = 0;
    for (int y = 0; y < 60; ++y) for (int x = 0; x < 60; ++x)
        if (d.grid().cell(x, y).material == id(d, "water") && y > 5 + (x - 5) + 20 - 20 + 0 && x < 5 + (y - 20) - 0 && y > 20) ++through;
    CHECK(through == 0, "water does not leak through a diagonal wall");
}

static void test_determinism_threads() {
    printf("[determinism: 1 thread vs 4 threads]\n");
    auto build = [](int threads) {
        auto s = std::make_unique<Simulation>(320, 192);   // 5 x 3 chunks
        s->set_threads(threads);
        s->set_seed(99);
        MaterialId rock = s->materials().find_by_name("rock");
        s->fill_rect(0, 180, 319, 191, rock);
        Rng r(5);
        const char* mats[] = {"sand", "water", "oil", "lava", "wood", "gunpowder", "snow", "acid"};
        for (int y = 40; y < 175; ++y) for (int x = 0; x < 320; ++x) {
            if (r.chance(0.18f)) s->set_pixel(x, y, s->materials().find_by_name(mats[r.below(8)]));
        }
        s->set_pixel(160, 100, s->materials().find_by_name("fire"));
        s->ignite(160, 101);
        for (int i = 0; i < 400; ++i) s->advance();
        return hash_grid(*s);
    };
    u64 h1 = build(1), h4 = build(4), h4b = build(4), h1b = build(1);
    CHECK(h1 == h1b, "same seed -> identical world (1 thread)");
    CHECK(h4 == h4b, "same seed -> identical world (4 threads)");
    CHECK(h1 == h4, "result does not depend on thread count");
}

static void test_fire() {
    printf("[fire]\n");
    {
        Simulation s(60, 60);
        MaterialId wood = id(s, "wood"), fire = id(s, "fire"), sand = id(s, "sand");
        s.fill_rect(10, 40, 20, 50, wood);
        s.fill_rect(30, 40, 40, 50, sand);
        // a torch: flames held against the wood for a second, and against the sand
        for (int i = 0; i < 60; ++i) { s.set_pixel(15, 39, fire); s.set_pixel(35, 39, fire); s.advance(); }
        run(s, 600);
        int burning = 0, burnt_wood = count_mat(s, wood);
        for (const Cell& c : s.grid().current_buffer()) if (c.material == wood && (c.flags & FLAG_ON_FIRE)) ++burning;
        printf("  wood left %d (of %d), burning %d\n", burnt_wood, 11 * 11, burning);
        CHECK(burnt_wood < 11 * 11 || burning > 0, "flames ignite adjacent wood");
        CHECK(count_mat(s, sand) == 11 * 11, "sand never burns");
        run(s, 4000);
        CHECK(count_mat(s, wood) == 0, "wood eventually burns out completely");
        CHECK(count_mat(s, fire) == 0, "flames burn out and do not persist forever");
    }
    {   // oil ignites and spreads far faster than wood
        auto time_to_burn = [](const char* mat) {
            Simulation s(100, 40);
            MaterialId m = s.materials().find_by_name(mat);
            s.fill_rect(0, 35, 99, 39, s.materials().find_by_name("rock"));
            s.fill_rect(10, 33, 89, 34, m);
            s.ignite(10, 33);
            for (int t = 1; t <= 4000; ++t) {
                s.advance();
                bool far_end = false;
                for (int y = 30; y < 36 && !far_end; ++y)
                    for (int x = 84; x < 90; ++x)
                        if (s.grid().cell(x, y).material == m && (s.grid().cell(x, y).flags & FLAG_ON_FIRE)) { far_end = true; break; }
                if (far_end) return t;
            }
            return 4000;
        };
        int t_oil = time_to_burn("oil"), t_wood = time_to_burn("wood");
        printf("  fire crossing 80px: oil %d frames, wood %d frames\n", t_oil, t_wood);
        CHECK(t_oil < t_wood, "oil burns/spreads faster than wood");
        CHECK(t_oil < 4000, "fire does spread along an oil strip");
    }
    {   // water extinguishes
        Simulation s(60, 60);
        MaterialId wood = id(s, "wood"), water = id(s, "water");
        hollow_box(s, 5, 10, 54, 55, id(s, "brickwork"));
        s.fill_rect(10, 50, 49, 52, wood);
        s.ignite(30, 51);
        run(s, 60);
        s.fill_rect(10, 20, 49, 49, water);
        run(s, 600);
        int burning = 0;
        for (const Cell& c : s.grid().current_buffer()) if (c.material == wood && (c.flags & FLAG_ON_FIRE)) ++burning;
        CHECK(burning == 0, "submerging burning wood in water puts it out");
    }
}

static void test_steam_cycle() {
    printf("[steam / condensation]\n");
    Simulation s(60, 60);
    hollow_box(s, 5, 5, 54, 54, id(s, "brickwork"));
    MaterialId steam = id(s, "steam"), water = id(s, "water");
    for (int y = 20; y < 30; ++y) for (int x = 20; x < 40; ++x) s.set_pixel(x, y, steam);
    int n = count_mat(s, steam);
    run(s, 60);
    CHECK(mean_y(s, steam) < 25.0, "steam rises");
    run(s, 1500);
    int w = count_mat(s, water), st = count_mat(s, steam);
    printf("  after 1560 frames: %d steam, %d water (started %d steam)\n", st, w, n);
    CHECK(w > 0, "steam condenses back into water");
    CHECK(st == 0, "every steam pixel eventually expires");
}

static void test_lava_water() {
    printf("[lava + water]\n");
    Simulation s(80, 60);
    hollow_box(s, 5, 5, 74, 54, id(s, "brickwork"));
    s.fill_rect(8, 40, 38, 51, id(s, "water"));
    s.fill_rect(42, 40, 71, 51, id(s, "lava"));
    int rock0 = count_mat(s, id(s, "rock"));
    run(s, 400);
    CHECK(count_mat(s, id(s, "rock")) > rock0, "lava cools to rock where it meets water");
    CHECK(count_mat(s, id(s, "steam")) + count_mat(s, id(s, "water")) > 0, "water becomes steam / condenses");
}

static void test_acid() {
    printf("[acid]\n");
    Simulation s(60, 60);
    MaterialId acid = id(s, "acid"), rock = id(s, "rock"), brick = id(s, "brickwork");
    s.fill_rect(10, 40, 30, 50, rock);
    s.fill_rect(35, 40, 55, 50, brick);
    s.fill_rect(10, 30, 30, 39, acid);
    s.fill_rect(35, 30, 55, 39, acid);
    int r0 = count_mat(s, rock), b0 = count_mat(s, brick);
    run(s, 800);
    CHECK(count_mat(s, rock) < r0, "acid dissolves rock");
    CHECK(count_mat(s, brick) == b0, "acid cannot dissolve brickwork");
}

static void test_explosions() {
    printf("[explosions / durability]\n");
    {
        Simulation s(100, 100);
        s.fill_rect(0, 50, 99, 99, id(s, "rock"));
        int r0 = count_mat(s, id(s, "rock"));
        ExplosionDesc d; d.center = {50, 50}; d.radius = 14; d.power = 3.0f; s.explode(d);   // gunpowder-class
        CHECK(count_mat(s, id(s, "rock")) == r0, "power 3 cannot break rock (durability 4)");
        d.power = 7.0f; s.explode(d);
        int r1 = count_mat(s, id(s, "rock"));
        CHECK(r1 < r0, "power 7 digs a crater in rock");
        printf("  crater removed %d rock pixels\n", r0 - r1);
    }
    {
        Simulation s(100, 100);
        s.fill_rect(0, 50, 99, 99, id(s, "brickwork"));
        int b0 = count_mat(s, id(s, "brickwork"));
        ExplosionDesc d; d.center = {50, 50}; d.radius = 20; d.power = 13.0f; s.explode(d);
        CHECK(count_mat(s, id(s, "brickwork")) == b0, "brickwork (durability 14) survives anything below 14");
    }
    {   // debris thrown by an explosion lands again: sand is conserved
        Simulation s(140, 100);
        hollow_box(s, 5, 5, 134, 94, id(s, "brickwork"));
        s.fill_rect(20, 70, 120, 90, id(s, "sand"));
        int n0 = count_mat(s, id(s, "sand"));
        ExplosionDesc d; d.center = {70, 75}; d.radius = 16; d.power = 5.0f; d.fire = 0.0f; s.explode(d);
        int in_flight = (int)s.particles().size();
        CHECK(in_flight > 50, "explosion throws sand as flying pixels");
        run(s, 600);
        int n1 = count_mat(s, id(s, "sand"));
        printf("  sand %d -> %d after blast (%zu particles left, %u lost in flight)\n", n0, n1, s.particles().size(), s.stats().particles_lost);
        CHECK(s.particles().empty(), "all flying pixels eventually land");
        CHECK(n1 >= n0 - 8, "thrown sand is conserved (lands back in the world)");
    }
    {   // gunpowder chain reaction emits explosion events
        Simulation s(100, 80);
        s.fill_rect(0, 70, 99, 79, id(s, "rock"));
        s.fill_rect(30, 60, 70, 69, id(s, "gunpowder"));
        int explosions = 0;
        s.on_event([&](const Event& e) { if (e.type == Event::EXPLOSION) ++explosions; });
        s.ignite(50, 60);
        run(s, 600);
        printf("  gunpowder pile produced %d explosions, %d powder left\n", explosions, count_mat(s, id(s, "gunpowder")));
        CHECK(explosions > 10, "burning gunpowder explodes pixel by pixel (chain reaction)");
        CHECK(count_mat(s, id(s, "gunpowder")) < 41 * 10 / 10, "(almost) the whole pile is consumed");
    }
}

static void test_sleeping() {
    printf("[dirty rects: settled worlds cost nothing]\n");
    Simulation s(256, 256);
    MaterialId rock = id(s, "rock"), sand = id(s, "sand");
    s.fill_rect(0, 240, 255, 255, rock);
    s.fill_rect(100, 150, 140, 200, sand);
    run(s, 800);
    run(s, 5);
    printf("  settled: %u cells updated in %u chunks\n", s.stats().cells_updated, s.stats().active_chunks);
    CHECK(s.stats().cells_updated == 0, "a fully settled world does no per-cell work");
    s.set_pixel(120, 100, sand);
    run(s, 2);
    CHECK(s.stats().cells_updated > 0, "disturbing it wakes the affected chunk again");
}

static void test_edges() {
    printf("[edge safety]\n");
    Simulation s(40, 40);
    s.set_pixel(-5, 3, id(s, "sand"));
    s.set_pixel(3, 500, id(s, "sand"));
    s.fill_rect(0, 0, 39, 39, id(s, "water"));
    s.fill_rect(0, 0, 39, 39, id(s, "sand"));
    s.fill_rect(0, 0, 39, 39, id(s, "steam"));
    s.fill_rect(0, 0, 39, 39, id(s, "fire"));
    s.fill_rect(0, 0, 39, 39, id(s, "lava"));
    run(s, 200);
    ExplosionDesc d; d.center = {-5, -5}; d.radius = 30; s.explode(d);
    d.center = {39, 39}; s.explode(d);
    run(s, 100);
    CHECK(true, "world edges / filled worlds do not crash");
}

int main() {
    test_mass_and_containment();
    test_density_layers();
    test_sand_pile();
    test_water_levels();
    test_no_tunnelling();
    test_determinism_threads();
    test_fire();
    test_steam_cycle();
    test_lava_water();
    test_acid();
    test_explosions();
    test_sleeping();
    test_edges();
    printf("\nphysics tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
