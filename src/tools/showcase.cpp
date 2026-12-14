// Builds a "material showcase" room and writes a PPM: notia_showcase out.ppm [frames]
#include "vampphysics/play/play.h"
#include <cstdio>
#include <cstdlib>
using namespace vampphysics; using namespace vampphysics::play;
static void run(Game& g, int n) { Input in; for (int i = 0; i < n; ++i) g.update(in); }
int main(int argc, char** argv) {
    GameConfig cfg; cfg.world_w = 512; cfg.world_h = 768; cfg.threads = 1; Game g(cfg); g.enemies.clear();
    auto& M = g.sim->materials(); auto id = [&](const char* n) { return M.find_by_name(n); };
    const int ax = 120, ay = 420, W = 240, H = 130;
    for (int y = ay - H; y <= ay + 10; ++y) for (int x = ax - 10; x <= ax + W + 10; ++x) g.sim->set_pixel(x, y, MATERIAL_NONE);
    for (int x = ax - 10; x <= ax + W + 10; ++x) for (int y = ay; y <= ay + 10; ++y) g.sim->set_pixel(x, y, id("granite_ground"));
    for (int y = ay - H; y <= ay; ++y) { for (int k = 0; k < 4; ++k) { g.sim->set_pixel(ax - 10 + k, y, id("rock")); g.sim->set_pixel(ax + W + 10 - k, y, id("rock")); } }
    for (int x = ax - 10; x <= ax + W + 10; ++x) for (int k = 0; k < 4; ++k) g.sim->set_pixel(x, ay - H + k, id("dense_rock"));
    auto box = [&](int x0, int y0, int x1, int y1, const char* m) { g.sim->fill_rect(x0, y0, x1, y1, id(m)); };
    // back row: structures
    box(ax + 4, ay - 40, ax + 30, ay - 1, "brickwork"); box(ax + 34, ay - 40, ax + 52, ay - 1, "wood"); box(ax + 56, ay - 40, ax + 74, ay - 1, "steel");
    box(ax + 78, ay - 30, ax + 92, ay - 1, "crystal_blue"); box(ax + 94, ay - 30, ax + 108, ay - 1, "magic_crystal"); box(ax + 110, ay - 30, ax + 124, ay - 1, "gem_red");
    box(ax + 126, ay - 30, ax + 140, ay - 1, "gold_vein"); box(ax + 142, ay - 30, ax + 156, ay - 1, "coal_vein"); box(ax + 158, ay - 30, ax + 172, ay - 1, "ice");
    box(ax + 174, ay - 30, ax + 188, ay - 1, "meat"); box(ax + 190, ay - 30, ax + 204, ay - 1, "lush_ground"); box(ax + 206, ay - 30, ax + 230, ay - 1, "volcanic_rock");
    // liquid tanks above
    const char* liq[] = {"water", "oil", "acid", "slime", "poison", "blood", "lava", "healthium", "teleportatium", "berserkium", "midas", "concentrated_mana"};
    for (int i = 0; i < 12; ++i) {
        int x0 = ax + 6 + i * 19; box(x0 - 1, ay - 100, x0 - 1, ay - 44, "dense_steel"); box(x0 + 17, ay - 100, x0 + 17, ay - 44, "dense_steel");
        box(x0, ay - 44, x0 + 16, ay - 44, "dense_steel"); box(x0, ay - 62, x0 + 16, ay - 45, liq[i]);
    }
    box(ax + 50, ay - 44, ax + 70, ay - 44, "dense_steel");
    g.sim->fill_rect(ax + 196, ay - 70, ax + 214, ay - 46, MATERIAL_NONE);
    g.player->teleport({(f32)ax + 60, (f32)ay - 41}); g.look.hat = 3;
    run(g, 80);
    g.sim->ignite(ax + 43, ay - 38);
    g.explode_at(Vec2f{(f32)ax + 105, (f32)ay - 60}, 8, 1.0f, 0.f, 0.3f, true);
    run(g, argc > 2 ? atoi(argv[2]) : 40);
    g.cam = {(f32)ax - 120.f, (f32)ay - 215.f}; g.shake = 0;
    Canvas cv; g.render(cv);
    FILE* f = fopen(argc > 1 ? argv[1] : "showcase.ppm", "wb"); fprintf(f, "P6\n%d %d\n255\n", cv.w, cv.h);
    for (int i = 0; i < cv.w * cv.h; ++i) fwrite(&cv.px[(size_t)i * 4], 1, 3, f); fclose(f);
}
