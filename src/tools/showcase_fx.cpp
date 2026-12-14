// Effects scene (snowy biome weather + dynamite blowing up a TNT stack): notia_showcase_fx out.ppm [frames_after_throw]
#include "vampphysics/play/play.h"
#include <cstdio>
#include <cstdlib>
using namespace vampphysics; using namespace vampphysics::play;
static void run(Game& g, int n) { Input in; for (int i = 0; i < n; ++i) g.update(in); }
int main(int argc, char** argv) {
    GameConfig cfg; cfg.world_w = 512; cfg.world_h = 768; cfg.threads = 1; Game g(cfg); g.enemies.clear();
    auto& M = g.sim->materials(); auto id = [&](const char* n) { return M.find_by_name(n); };
    const int ax = 140, ay = 250, W = 220, H = 120;
    for (int y = ay - H; y <= ay + 12; ++y) for (int x = ax - 10; x <= ax + W + 10; ++x) g.sim->set_pixel(x, y, MATERIAL_NONE);
    for (int x = ax - 10; x <= ax + W + 10; ++x) for (int y = ay; y <= ay + 12; ++y) g.sim->set_pixel(x, y, y < ay + 3 ? id("snow") : id("snowrock"));
    auto box = [&](int x0, int y0, int x1, int y1, const char* m) { g.sim->fill_rect(x0, y0, x1, y1, id(m)); };
    box(ax + 5, ay - 6, ax + 60, ay - 1, "snow");                                  // drift
    box(ax + 70, ay - 14, ax + 100, ay - 1, "lava"); box(ax + 70, ay - 15, ax + 72, ay - 1, "obsidian"); box(ax + 98, ay - 15, ax + 100, ay - 1, "obsidian");
    box(ax + 104, ay - 10, ax + 124, ay - 1, "water"); box(ax + 126, ay - 10, ax + 140, ay - 1, "acid");
    box(ax + 150, ay - 20, ax + 172, ay - 1, "tnt"); box(ax + 176, ay - 8, ax + 190, ay - 1, "gold"); box(ax + 192, ay - 16, ax + 206, ay - 1, "crystal_blue");
    box(ax + 8, ay - 44, ax + 24, ay - 41, "wood_wall"); box(ax + 8, ay - 41, ax + 8, ay - 30, "wood_wall");
    g.player->teleport({(f32)ax + 140, (f32)ay - 1}); g.look.hat = 2; run(g, 30);
    Shot sh; sh.spell = SP_DYNAMITE; g.fire_shot(sh, Vec2f{(f32)ax + 130, (f32)ay - 40}, Vec2f{0.9f, 0.3f}, true);
    run(g, argc > 2 ? atoi(argv[2]) : 100);
    g.cam = {(f32)ax - 90.f, (f32)ay - 165.f}; g.shake = 0;
    Canvas cv; g.render(cv);
    FILE* f = fopen(argc > 1 ? argv[1] : "fx.ppm", "wb"); fprintf(f, "P6\n%d %d\n255\n", cv.w, cv.h);
    for (int i = 0; i < cv.w * cv.h; ++i) fwrite(&cv.px[(size_t)i * 4], 1, 3, f); fclose(f);
}
