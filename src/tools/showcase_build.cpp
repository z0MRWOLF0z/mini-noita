// Teardown-style collapse + survival-build HUD: notia_showcase_build out.ppm frames_after_blast
#include "vampphysics/play/play.h"
#include <cstdio>
#include <cstdlib>
using namespace vampphysics; using namespace vampphysics::play;
static void run(Game& g, int n) { Input in; for (int i = 0; i < n; ++i) g.update(in); }
int main(int argc, char** argv) {
    GameConfig cfg; cfg.world_w = 512; cfg.world_h = 768; cfg.threads = 1; Game g(cfg); g.enemies.clear();
    auto& M = g.sim->materials(); auto id = [&](const char* n) { return M.find_by_name(n); };
    const int ax = 140, ay = 420, W = 230, H = 110;
    for (int y = ay - H; y <= ay + 12; ++y) for (int x = ax - 10; x <= ax + W + 10; ++x) g.sim->set_pixel(x, y, MATERIAL_NONE);
    for (int x = ax - 10; x <= ax + W + 10; ++x) for (int y = ay; y <= ay + 12; ++y) g.sim->set_pixel(x, y, id("granite_ground"));
    for (int y = ay - H; y <= ay; ++y) for (int k = 0; k < 4; ++k) { g.sim->set_pixel(ax - 10 + k, y, id("rock")); g.sim->set_pixel(ax + W + 10 - k, y, id("rock")); }
    for (int x = ax - 10; x <= ax + W + 10; ++x) for (int k = 0; k < 4; ++k) g.sim->set_pixel(x, ay - H + k, id("rock"));
    auto box = [&](int x0, int y0, int x1, int y1, const char* m) { g.sim->fill_rect(x0, y0, x1, y1, id(m)); };
    // a little castle: two towers joined by a wooden bridge, plus a stone arch
    box(ax + 30, ay - 64, ax + 49, ay - 1, "brick"); box(ax + 120, ay - 64, ax + 139, ay - 1, "brick");
    box(ax + 50, ay - 44, ax + 119, ay - 40, "wood"); box(ax + 28, ay - 70, ax + 51, ay - 65, "brick"); box(ax + 118, ay - 70, ax + 141, ay - 65, "brick");
    box(ax + 170, ay - 30, ax + 175, ay - 1, "rock"); box(ax + 195, ay - 30, ax + 200, ay - 1, "rock"); box(ax + 166, ay - 36, ax + 204, ay - 31, "rock");
    box(ax + 60, ay - 39, ax + 110, ay - 1, "water");
    g.player->teleport({(f32)ax + 8, (f32)ay - 1}); g.build_state = 1; g.build_mode = true; g.build_mat = 13; run(g, 40);
    for (int x = 0; x < 6; ++x) for (int y = 0; y < 6; ++y) g.sim->set_pixel(ax + 18 + x, ay - 6 - y, MATERIAL_NONE);
    g.explode_at(Vec2f{(f32)ax + 40, (f32)ay - 8}, 14, 9.f, 0.f, 0.3f, true);      // knock out the base of the left tower
    g.explode_at(Vec2f{(f32)ax + 184, (f32)ay - 12}, 10, 8.f, 0.f, 0.3f, true);
    g.explode_at(Vec2f{(f32)ax + 128, (f32)ay - 10}, 14, 9.f, 0.f, 0.3f, true);
    run(g, argc > 2 ? atoi(argv[2]) : 40);
    g.cam = {(f32)ax - 20.f, (f32)ay - 175.f}; g.shake = 0;
    Input in; in.mx = 120; in.my = 200; g.update(in);
    Canvas cv; g.render(cv);
    FILE* f = fopen(argc > 1 ? argv[1] : "build.ppm", "wb"); fprintf(f, "P6\n%d %d\n255\n", cv.w, cv.h);
    for (int i = 0; i < cv.w * cv.h; ++i) fwrite(&cv.px[(size_t)i * 4], 1, 3, f); fclose(f);
    printf("collapsed chunks: %d, bodies: %zu\n", g.collapsed_total, g.bodies->body_count());
}
