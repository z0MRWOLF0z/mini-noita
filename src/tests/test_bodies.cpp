// Tests for pixel rigid bodies (Box2D + marching squares + grid stamping).
#include "vampphysics/pixelbody.h"
#include <cmath>
#include <cstdio>

using namespace vampphysics;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    printf("  FAIL %s:%d  %s   [%s]\n", __FILE__, __LINE__, msg, #cond); } } while (0)

static MaterialId id(Simulation& s, const char* n) { return s.materials().find_by_name(n); }
static void run(Simulation& s, int n) { for (int i = 0; i < n; ++i) s.advance(); }
static int count_mat(const Simulation& s, MaterialId m) {
    int n = 0; for (const Cell& c : s.grid().current_buffer()) if (c.material == m) ++n; return n;
}
static int count_body_cells(const Simulation& s) {
    int n = 0; for (const Cell& c : s.grid().current_buffer()) if (c.flags & FLAG_BODY) ++n; return n;
}
static f32 tri_area(const std::vector<Tri>& t) {
    f32 a = 0;
    for (auto& q : t) a += std::fabs((q.x[1] - q.x[0]) * (q.y[2] - q.y[0]) - (q.x[2] - q.x[0]) * (q.y[1] - q.y[0])) * 0.5f;
    return a;
}

static void test_shapes() {
    printf("[shape generation]\n");
    {   std::vector<u8> m(10 * 6, 1);
        auto t = triangulate_mask(m, 10, 6);
        CHECK(std::fabs(tri_area(t) - 60.0f) < 0.01f, "rectangle triangulates to its exact area");
        CHECK(t.size() == 2, "rectangle is just two triangles (collinear points removed)");
    }
    {   // L shape: 6x6 with 3x3 corner removed => area 27
        std::vector<u8> m(36, 1);
        for (int y = 0; y < 3; ++y) for (int x = 3; x < 6; ++x) m[y * 6 + x] = 0;
        auto t = triangulate_mask(m, 6, 6, 0.1f);
        CHECK(std::fabs(tri_area(t) - 27.0f) < 0.01f, "concave L shape keeps exact area");
    }
    {   // disc: area close to pi r^2, shape smoothed
        int r = 12, d = 2 * r + 1; std::vector<u8> m(d * d, 0); int px = 0;
        for (int y = 0; y < d; ++y) for (int x = 0; x < d; ++x) if ((x - r) * (x - r) + (y - r) * (y - r) <= r * r) { m[y * d + x] = 1; ++px; }
        auto t = triangulate_mask(m, d, d);
        printf("  disc: %d px, polygon area %.1f, %zu triangles\n", px, tri_area(t), t.size());
        CHECK(std::fabs(tri_area(t) - px) < px * 0.06f, "disc polygon area within 6% of pixel count");
        CHECK(t.size() < 40, "disc outline is simplified (not one edge per pixel)");
    }
    {   // two separate blobs
        std::vector<u8> m(12 * 4, 0);
        for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) { m[y * 12 + x] = 1; m[y * 12 + 8 + x] = 1; }
        auto t = triangulate_mask(m, 12, 4);
        CHECK(std::fabs(tri_area(t) - 32.0f) < 0.01f, "separate components both triangulated");
    }
    {   // single pixel must survive simplification
        std::vector<u8> m(1, 1);
        auto t = triangulate_mask(m, 1, 1);
        CHECK(std::fabs(tri_area(t) - 1.0f) < 0.01f, "a one-pixel body still gets a collider");
    }
}

static void floor_world(Simulation& s, int w, int h) {
    s.fill_rect(0, h - 6, w - 1, h - 1, id(s, "rock"));
}

static void test_fall_and_rest() {
    printf("[body falls, lands, sleeps]\n");
    Simulation s(160, 120);
    floor_world(s, 160, 120);
    PixelBodySystem pb(s);
    BodyId b = pb.spawn_rect(70, 20, 16, 12, id(s, "wood"));
    CHECK(b != BODY_NONE, "spawn works");
    run(s, 20);
    PixelBodyInfo i0; pb.info(b, i0);
    run(s, 300);
    PixelBodyInfo i1; pb.info(b, i1);
    printf("  y: %.1f -> %.1f (floor top at y=114), angle %.3f, awake=%d\n", i0.position.y, i1.position.y, i1.angle, (int)i1.awake);
    CHECK(i1.position.y > i0.position.y + 20, "gravity pulls the body down");
    CHECK(i1.position.y + 6.0f <= 114.6f && i1.position.y + 6.0f >= 112.5f, "body rests ON the floor (no tunnelling, no float)");
    CHECK(std::fabs(i1.angle) < 0.1f, "a box lands flat");
    CHECK(!i1.awake, "resting body goes to sleep");
    int body_px = count_body_cells(s);
    CHECK(std::abs(body_px - 16 * 12) <= 6, "body occupies ~192 grid pixels while at rest");
    CHECK(count_mat(s, id(s, "wood")) == body_px, "its pixels are real wood cells in the grid");
}

static void test_fast_no_tunnel() {
    printf("[fast body vs thin floor]\n");
    Simulation s(100, 200);
    s.fill_rect(0, 180, 99, 183, id(s, "rock"));       // 4 px floor
    PixelBodySystem pb(s);
    BodyId b = pb.spawn_rect(40, 5, 8, 8, id(s, "metal"));
    run(s, 400);
    PixelBodyInfo i; pb.info(b, i);
    printf("  metal block ended at y=%.1f\n", i.position.y);
    CHECK(i.position.y < 180.0f, "heavy falling block stays above a thin floor");
}

static void test_water_displacement() {
    printf("[bodies displace fluids, matter conserved]\n");
    Simulation s(120, 100);
    MaterialId brick = id(s, "brickwork"), water = id(s, "water");
    for (int t = 0; t < 3; ++t) {
        s.fill_rect(10 + t, 20 + t, 109 - t, 20 + t, brick); s.fill_rect(10 + t, 94 - t, 109 - t, 94 - t, brick);
        s.fill_rect(10 + t, 20 + t, 10 + t, 94 - t, brick); s.fill_rect(109 - t, 20 + t, 109 - t, 94 - t, brick);
    }
    s.fill_rect(13, 60, 106, 91, water);
    run(s, 200);
    int w0 = count_mat(s, water);
    PixelBodySystem pb(s);
    pb.spawn_rect(50, 30, 14, 14, id(s, "rock"));
    run(s, 400);
    int w1 = count_mat(s, water) + (int)s.particles().size();
    printf("  water %d -> %d\n", w0, w1);
    CHECK(w0 == w1, "dropping a rock in water neither deletes nor duplicates water");
    CHECK(count_body_cells(s) >= 14 * 14 - 8, "the rock is still fully drawn");
}


static void test_buoyancy() {
    printf("[buoyancy]\n");
    Simulation s(140, 130);
    MaterialId brick = id(s, "brickwork"), water = id(s, "water");
    for (int t = 0; t < 3; ++t) {
        s.fill_rect(10 + t, 20 + t, 129 - t, 20 + t, brick); s.fill_rect(10 + t, 124 - t, 129 - t, 124 - t, brick);
        s.fill_rect(10 + t, 20 + t, 10 + t, 124 - t, brick); s.fill_rect(129 - t, 20 + t, 129 - t, 124 - t, brick);
    }
    s.fill_rect(13, 60, 126, 121, water);      // 62 px deep
    PixelBodySystem pb(s);
    BodyId wood = pb.spawn_rect(30, 30, 20, 16, id(s, "wood"));
    BodyId rock = pb.spawn_rect(90, 30, 16, 16, id(s, "rock"));
    BodyId ice  = pb.spawn_rect(60, 30, 16, 16, id(s, "ice"));
    run(s, 700);
    PixelBodyInfo iw, ir, ii; pb.info(wood, iw); pb.info(rock, ir); pb.info(ice, ii);
    // find the water surface
    int surface = 999; for (int y = 21; y < 124; ++y) { if (s.grid().cell(20, y).material == water) { surface = y; break; } }
    printf("  surface y=%d  wood y=%.1f  ice y=%.1f  rock y=%.1f (floor at 121)\n", surface, iw.position.y, ii.position.y, ir.position.y);
    CHECK(iw.position.y < 118.0f - 4.0f, "a wooden crate floats");
    CHECK(iw.position.y > surface - 8.0f && iw.position.y < surface + 8.0f, "floating wood sits at the surface");
    CHECK(ir.position.y > 110.0f, "a rock sinks to the bottom");
    CHECK(ii.position.y < ir.position.y - 20.0f, "ice (0.9) floats where rock (2.0) sinks");
    // wood is 60% as dense as water: ~60% of it below the surface
    f32 sub = (iw.position.y + 8.0f - surface) / 16.0f;
    printf("  wood submerged fraction ~%.2f (expected ~0.60)\n", sub);
    CHECK(sub > 0.35f && sub < 0.85f, "wood floats with roughly 60%% of its height submerged");
}

static void test_split() {
    printf("[carving splits a body]\n");
    Simulation s(120, 100);
    floor_world(s, 120, 100);
    PixelBodySystem pb(s);
    BodyId b = pb.spawn_rect(40, 60, 40, 8, id(s, "wood"));
    run(s, 120);
    CHECK(pb.body_count() == 1, "one plank");
    PixelBodyInfo i; pb.info(b, i);
    i32 removed = pb.carve({i.position.x, i.position.y}, 5.0f);
    run(s, 5);
    printf("  carved %d px, bodies now %zu\n", removed, pb.body_count());
    CHECK(removed > 30, "carve removed pixels");
    CHECK(pb.body_count() == 2, "plank cut in the middle becomes two bodies");
    run(s, 200);
    int px = 0; for (auto& bi : pb.bodies()) px += bi.pixel_count;
    CHECK(px == 40 * 8 - removed, "no pixels lost or gained by splitting");
}

static void test_explosion() {
    printf("[explosion vs bodies]\n");
    Simulation s(160, 120);
    floor_world(s, 160, 120);
    PixelBodySystem pb(s);
    BodyId wood = pb.spawn_rect(60, 90, 20, 18, id(s, "wood"));
    BodyId metal = pb.spawn_rect(100, 90, 20, 18, id(s, "metal"));
    run(s, 80);
    PixelBodyInfo w0, m0; pb.info(wood, w0); pb.info(metal, m0);
    ExplosionDesc d; d.center = {90, 105}; d.radius = 18; d.power = 5.0f; d.fire = 0.0f;
    s.explode(d);
    run(s, 30);
    size_t n_after = pb.body_count();
    int px = 0; for (auto& bi : pb.bodies()) px += bi.pixel_count;
    printf("  bodies %zu, pixels %d (wood 360 + metal 360 before)\n", n_after, px);
    // wood (durability 2) is broken by power 5, metal (durability 6) is not
    PixelBodyInfo m1; bool metal_alive = pb.info(metal, m1);
    CHECK(metal_alive, "metal body survives a power-5 blast (durability 6)");
    CHECK(px < 720, "wood pixels were blown off");
    if (metal_alive) CHECK(m1.position.x > m0.position.x + 1.0f || m1.position.y < m0.position.y - 1.0f, "blast shoves the metal body");
}

static void test_burning() {
    printf("[burning bodies]\n");
    Simulation s(100, 100);
    floor_world(s, 100, 100);
    PixelBodySystem pb(s);
    pb.spawn_rect(40, 80, 14, 10, id(s, "wood"));
    run(s, 100);
    int before = 0; for (auto& bi : pb.bodies()) before += bi.pixel_count;
    // light it
    for (int y = 70; y < 95; ++y) for (int x = 30; x < 70; ++x) {
        const Cell& c = s.grid().cell(x, y);
        if ((c.flags & FLAG_BODY) && c.material == id(s, "wood")) { s.ignite(x, y); break; }
    }
    run(s, 2500);
    int after = 0; for (auto& bi : pb.bodies()) after += bi.pixel_count;
    printf("  wood body pixels %d -> %d\n", before, after);
    CHECK(after < before, "a burning wooden body is consumed pixel by pixel");
}

static void test_stack() {
    printf("[stacking]\n");
    Simulation s(120, 140);
    floor_world(s, 120, 140);
    PixelBodySystem pb(s);
    BodyId a = pb.spawn_rect(50, 118, 20, 14, id(s, "brick"));
    BodyId b = pb.spawn_rect(52, 100, 16, 14, id(s, "brick"));
    BodyId c = pb.spawn_rect(54, 82, 12, 14, id(s, "brick"));
    run(s, 600);
    PixelBodyInfo ia, ib, ic; pb.info(a, ia); pb.info(b, ib); pb.info(c, ic);
    printf("  y: %.1f %.1f %.1f   x: %.1f %.1f %.1f\n", ia.position.y, ib.position.y, ic.position.y, ia.position.x, ib.position.x, ic.position.x);
    CHECK(ia.position.y > ib.position.y && ib.position.y > ic.position.y, "stack order preserved");
    CHECK(std::fabs(ic.position.x - ia.position.x) < 6.0f, "tower does not topple");
    CHECK(!ia.awake && !ib.awake && !ic.awake, "the whole tower falls asleep");
}

static void test_rolling() {
    printf("[round bodies roll downhill]\n");
    Simulation s(200, 120);
    // a ramp of rock descending to the right
    for (int x = 0; x < 200; ++x) { int top = 40 + x / 2; if (top > 114) top = 114; s.fill_rect(x, top, x, 119, id(s, "rock")); }
    PixelBodySystem pb(s);
    BodyId b = pb.spawn_disc(20, 20, 6, id(s, "rock"));
    PixelBodyInfo i0; pb.info(b, i0);
    run(s, 300);
    PixelBodyInfo i1; pb.info(b, i1);
    printf("  disc x: %.1f -> %.1f, y %.1f\n", i0.position.x, i1.position.x, i1.position.y);
    CHECK(i1.position.x > i0.position.x + 50, "a disc rolls down a 27 degree slope");
    CHECK(i1.position.y < 120, "and stays inside the world");
}

static void test_extract() {
    printf("[terrain -> body]\n");
    Simulation s(100, 100);
    floor_world(s, 100, 100);
    s.fill_rect(40, 50, 55, 60, id(s, "rock"));            // floating chunk
    PixelBodySystem pb(s);
    BodyId b = pb.extract_region(38, 48, 57, 62);
    CHECK(b != BODY_NONE, "chunk extracted");
    run(s, 300);
    PixelBodyInfo i; pb.info(b, i);
    CHECK(i.position.y > 80, "the floating chunk falls");
}

int main() {
    test_shapes();
    test_fall_and_rest();
    test_fast_no_tunnel();
    test_water_displacement();
    test_buoyancy();
    test_split();
    test_explosion();
    test_burning();
    test_stack();
    test_rolling();
    test_extract();
    printf("\nbody tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
