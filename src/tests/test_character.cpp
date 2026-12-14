// Tests for the kinematic character controller.
#include "vampphysics/character.h"
#include "vampphysics/pixelbody.h"
#include <cmath>
#include <cstdio>

using namespace vampphysics;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    printf("  FAIL %s:%d  %s   [%s]\n", __FILE__, __LINE__, msg, #cond); } } while (0)

static MaterialId id(Simulation& s, const char* n) { return s.materials().find_by_name(n); }

// Step the world and the character together, like the game loop does.
static void tick(Simulation& s, Character& c, const CharacterInput& in, int n = 1) {
    for (int i = 0; i < n; ++i) { c.update(in); s.advance(); }
}

static void floor_world(Simulation& s, int w, int h) { s.fill_rect(0, h - 6, w - 1, h - 1, id(s, "rock")); }

static void test_gravity_and_landing() {
    printf("[gravity and landing]\n");
    Simulation s(200, 120);
    floor_world(s, 200, 120);
    Character c(s, {100, 40});
    tick(s, c, {}, 120);
    CHECK(c.grounded, "character lands");
    CHECK(std::fabs(c.pos.y - 114.0f) < 0.01f, "feet rest exactly on the floor surface");
    CHECK(c.vel.y == 0.0f, "no residual fall speed");
    CHECK(!c.blocked_at(c.pos.x, c.pos.y), "never ends up inside the floor");
}

static void test_walk_and_walls() {
    printf("[walking, walls, steps]\n");
    Simulation s(200, 120);
    floor_world(s, 200, 120);
    Character c(s, {40, 114});
    tick(s, c, {}, 5);
    CharacterInput right; right.move_x = 1;
    f32 x0 = c.pos.x;
    tick(s, c, right, 30);
    printf("  walked %.1f px in 0.5s\n", c.pos.x - x0);
    CHECK(c.pos.x - x0 > 25 && c.pos.x - x0 < 40, "walks at roughly walk_speed");
    // wall
    s.fill_rect(100, 80, 104, 113, id(s, "rock"));
    tick(s, c, right, 120);
    CHECK(c.pos.x + 3.0f <= 100.01f, "stopped by a tall wall");
    CHECK(c.pos.x + 3.0f >= 98.0f, "walks right up to the wall");
    // small ledge (2px) is walked over; 6px ledge is not
    Simulation s2(200, 120);
    floor_world(s2, 200, 120);
    s2.fill_rect(80, 112, 89, 113, id(s2, "rock"));   // 2px step
    s2.fill_rect(130, 108, 139, 113, id(s2, "rock")); // 6px step
    Character d(s2, {60, 114});
    tick(s2, d, {}, 5);
    f32 min_y = d.pos.y;
    for (int i = 0; i < 90; ++i) { d.update(right); s2.advance(); min_y = std::min(min_y, d.pos.y); }
    CHECK(d.pos.x > 85, "steps up a 2px ledge");
    CHECK(min_y < 112.5f, "and stands on top of it");
    tick(s2, d, right, 200);
    CHECK(d.pos.x + 3.0f <= 130.01f, "6px ledge blocks (step_height is 3)");
}

static void test_slope_walking() {
    printf("[slopes]\n");
    Simulation s(240, 120);
    floor_world(s, 240, 120);
    // 1:1 staircase of dirt rising to the right
    for (int x = 60; x < 120; ++x) s.fill_rect(x, 114 - (x - 60) / 2, x, 113, id(s, "rock"));
    Character c(s, {40, 114});
    tick(s, c, {}, 5);
    CharacterInput right; right.move_x = 1;
    tick(s, c, right, 200);
    printf("  after slope: x=%.1f y=%.1f grounded=%d\n", c.pos.x, c.pos.y, (int)c.grounded);
    CHECK(c.pos.x > 125, "climbs a 26 degree slope");
    CHECK(c.grounded, "is grounded on the slope top");
    CharacterInput left; left.move_x = -1;
    // descending must not launch the character into the air
    bool airborne = false;
    for (int i = 0; i < 200; ++i) { c.update(left); s.advance(); if (c.pos.x > 70 && c.pos.x < 115 && !c.grounded) airborne = true; }
    CHECK(!airborne, "stays glued to the ground walking down a slope");
}

static void test_levitation() {
    printf("[levitation]\n");
    Simulation s(200, 200);
    floor_world(s, 200, 200);
    Character c(s, {100, 194});
    tick(s, c, {}, 5);
    CharacterInput up; up.levitate = true;
    tick(s, c, up, 60);
    printf("  1s of levitation: y=%.1f, fuel left %.2fs\n", c.pos.y, c.levitation);
    CHECK(c.pos.y < 194 - 40, "rises while levitating");
    CHECK(c.levitation < c.config().levitation_max - 0.5f, "fuel is consumed");
    // exhaust fuel -> falls back
    tick(s, c, up, 300);
    CHECK(c.levitation == 0.0f, "fuel runs out");
    f32 yTop = c.pos.y;
    tick(s, c, up, 30);
    CHECK(c.pos.y >= yTop, "without fuel the character falls even if the key is held");
    tick(s, c, {}, 200);
    CHECK(c.grounded, "lands again");
    tick(s, c, {}, 600);
    CHECK(c.levitation > c.config().levitation_max - 0.01f, "fuel recharges on the ground");
    // head bump
    Simulation s3(200, 200);
    floor_world(s3, 200, 200);
    s3.fill_rect(90, 150, 110, 154, id(s3, "rock"));
    Character h(s3, {100, 194});
    tick(s3, h, {}, 5);
    tick(s3, h, up, 120);
    CHECK(h.pos.y - h.config().height >= 154.5f, "cannot fly through a ceiling");
    CHECK(!h.blocked_at(h.pos.x, h.pos.y), "head bump never embeds the body");
}

static void test_swimming() {
    printf("[liquids]\n");
    Simulation s(200, 160);
    floor_world(s, 200, 160);
    s.fill_rect(60, 80, 140, 153, id(s, "water"));
    s.fill_rect(59, 80, 59, 153, id(s, "rock"));
    s.fill_rect(141, 80, 141, 153, id(s, "rock"));
    for (int i = 0; i < 30; ++i) s.advance();
    Character c(s, {100, 60});
    tick(s, c, {}, 60);
    CHECK(c.in_liquid, "detects being in water");
    f32 y = c.pos.y;
    tick(s, c, {}, 60);
    CHECK(c.pos.y - y < 60, "sinks slowly (drag)");
    CharacterInput up; up.levitate = true;
    f32 fuel = c.levitation;
    bool burned = false;
    for (int i = 0; i < 200; ++i) {
        bool wet = c.in_liquid;
        c.update(up); s.advance();
        if (wet && c.in_liquid && c.levitation < fuel - 1e-4f) burned = true;
        if (!c.in_liquid) break;
        fuel = c.levitation;
    }
    CHECK(c.pos.y < 100, "can swim back up");
    CHECK(!burned, "swimming does not burn levitation fuel");
    // drowning
    Character d(s, {100, 150});
    d.breath = 0.2f;
    tick(s, d, {}, 1);
    f32 hp0 = d.health;
    tick(s, d, {}, 60);
    printf("  breath %.2f hp %.1f -> %.1f head_under=%d\n", d.breath, hp0, d.health, (int)d.head_under_liquid);
    CHECK(d.head_under_liquid, "head under water detected");
    CHECK(d.health < hp0 - 5, "drowning hurts once breath is gone");
    // breath refills in air
    Character e(s, {40, 114});
    e.breath = 1.0f;
    tick(s, e, {}, 120);
    CHECK(e.breath > 2.5f, "breath recovers out of water");
}

static void test_hazards() {
    printf("[fire, lava, acid]\n");
    {   Simulation s(200, 120);
        floor_world(s, 200, 120);
        s.fill_rect(70, 100, 130, 113, id(s, "lava"));
        s.fill_rect(69, 100, 69, 113, id(s, "rock")); s.fill_rect(131, 100, 131, 113, id(s, "rock"));
        for (int i = 0; i < 10; ++i) s.advance();
        Character c(s, {100, 90});
        tick(s, c, {}, 120);
        printf("  lava: hp %.1f burning=%d dead=%d\n", c.health, (int)c.burning, (int)c.dead);
        CHECK(c.burning, "lava ignites the character");
        CHECK(c.dead, "lava is lethal within a couple of seconds");
        Character dead = c;
        Vec2f p = dead.pos;
        CharacterInput right; right.move_x = 1;
        dead.update(right);
        CHECK(dead.pos.x == p.x && dead.pos.y == p.y, "dead characters do not move");
    }
    {   Simulation s(200, 120);
        floor_world(s, 200, 120);
        Character c(s, {100, 114});
        tick(s, c, {}, 5);
        s.set_pixel(100, 110, id(s, "fire"));   // fire in the body
        tick(s, c, {}, 2);
        CHECK(c.burning, "touching fire sets the character on fire");
        f32 hp = c.health;
        tick(s, c, {}, 60);
        CHECK(c.health < hp, "burning deals damage over time");
        // water extinguishes
        Simulation w(200, 120);
        floor_world(w, 200, 120);
        w.fill_rect(80, 90, 120, 113, id(w, "water"));
        Character d(w, {100, 100});
        d.burning = true; d.burn_time = 4.0f;
        tick(w, d, {}, 5);
        CHECK(!d.burning, "water puts the fire out");
    }
    {   Simulation s(200, 120);
        floor_world(s, 200, 120);
        s.fill_rect(80, 90, 120, 113, id(s, "acid"));
        Character c(s, {100, 100});
        tick(s, c, {}, 60);
        CHECK(c.health < c.config().max_health - 5, "acid hurts");
    }
    {   // a burning character ignites wooden scenery next to it
        Simulation s(200, 120);
        floor_world(s, 200, 120);
        s.fill_rect(104, 90, 110, 113, id(s, "wood"));
        Character c(s, {100, 114});
        tick(s, c, {}, 5);
        c.burning = true; c.burn_time = 100.0f;
        int fires = 0;
        for (int i = 0; i < 300; ++i) {
            c.update({}); s.advance();
            c.burn_time = 100.0f; c.health = c.config().max_health;
        }
        for (const Cell& cell : s.grid().current_buffer())
            if (cell.material == id(s, "fire") || (cell.flags & FLAG_ON_FIRE)) ++fires;
        CHECK(fires > 0, "a burning character spreads fire to flammable terrain");
    }
}

static void test_powder_and_bodies() {
    printf("[powder and bodies]\n");
    {   Simulation s(200, 120);
        floor_world(s, 200, 120);
        Character c(s, {100, 80});
        // pour sand on the character's path: it must be solid ground, not ignored
        s.fill_rect(70, 106, 130, 113, id(s, "sand"));
        for (int i = 0; i < 20; ++i) s.advance();
        tick(s, c, {}, 120);
        CHECK(c.grounded, "stands on a sand pile");
        CHECK(!c.blocked_at(c.pos.x, c.pos.y), "not embedded in sand");
    }
    {   Simulation s(200, 120);
        floor_world(s, 200, 120);
        PixelBodySystem pb(s);
        pb.spawn_rect(90, 100, 20, 8, id(s, "wood"));
        for (int i = 0; i < 200; ++i) s.advance();
        Character c(s, {100, 60});
        tick(s, c, {}, 200);
        CHECK(c.grounded, "stands on a rigid body");
        CHECK(c.pos.y < 112.0f, "is on top of the body, not the floor");
    }
}

static void test_world_edges() {
    printf("[world edges]\n");
    Simulation s(100, 100);
    Character c(s, {50, 50});
    CharacterInput right; right.move_x = 1; right.levitate = true;
    tick(s, c, right, 600);
    CHECK(c.pos.x >= 0 && c.pos.x <= 100, "cannot leave the world horizontally");
    CHECK(c.pos.y <= 100 && c.pos.y - c.config().height >= -0.01f, "cannot leave the world vertically");
    CHECK(c.pos.x == c.pos.x && c.pos.y == c.pos.y, "no NaNs");
}

static void test_determinism() {
    printf("[determinism]\n");
    auto run = [](Vec2f& out) {
        Simulation s(200, 120);
        s.set_seed(7);
        floor_world(s, 200, 120);
        s.fill_rect(60, 60, 90, 100, id(s, "water"));
        Character c(s, {40, 114});
        for (int i = 0; i < 400; ++i) {
            CharacterInput in; in.move_x = (i / 60) % 2 ? -1.0f : 1.0f; in.levitate = (i % 90) < 20;
            c.update(in); s.advance();
        }
        out = c.pos;
    };
    Vec2f a, b; run(a); run(b);
    CHECK(a.x == b.x && a.y == b.y, "same inputs and seed give the same trajectory");
}

int main() {
    test_gravity_and_landing();
    test_walk_and_walls();
    test_slope_walking();
    test_levitation();
    test_swimming();
    test_hazards();
    test_powder_and_bodies();
    test_world_edges();
    test_determinism();
    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
