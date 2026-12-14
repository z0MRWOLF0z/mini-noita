// Gallery of every part-four material in its own cup: notia_showcase_part4 out.ppm [frames]
#include "vampphysics/play/play.h"
#include <cstdio>
#include <cstdlib>
using namespace vampphysics; using namespace vampphysics::play;
static void run(Game& g, int n) { Input in; for (int i = 0; i < n; ++i) g.update(in); }
int main(int argc, char** argv) {
    GameConfig cfg; cfg.world_w = 512; cfg.world_h = 768; cfg.threads = 1; Game g(cfg); g.enemies.clear();
    auto& M = g.sim->materials(); auto id = [&](const char* n) { return M.find_by_name(n); };
    MaterialId first = id("limestone"), last = id("nerve_gas"), wall = id("bedrock");
    const int COLS = 15, PX = 31, PY = 36, ox = 20, oy = 300;     // cup pitch 31x36
    const int W = COLS * PX + 8, rows = ((int)(last - first + 1) + COLS - 1) / COLS;
    for (int y = oy - 20; y <= oy + rows * PY + 8; ++y) for (int x = ox - 12; x <= ox + W + 12; ++x) g.sim->set_pixel(x, y, MATERIAL_NONE);
    int n = 0;
    for (MaterialId m = first; m <= last; ++m, ++n) {
        int cx = ox + (n % COLS) * PX, cy = oy + (n / COLS) * PY;       // top-left of the cup
        g.sim->fill_rect(cx, cy, cx + 29, cy + 33, wall); g.sim->fill_rect(cx + 1, cy + 1, cx + 28, cy + 32, MATERIAL_NONE);
        const MaterialProps& p = M[m];
        int top = p.type == CellType::Solid || p.type == CellType::Gas ? 1 : p.type == CellType::Powder ? 16 : 12;
        g.sim->fill_rect(cx + 1, cy + top, cx + 28, cy + 32, m);
        if (p.type == CellType::Gas) g.sim->fill_rect(cx, cy - 1, cx + 29, cy, wall);   // lid: gases stay in their jar
    }
    g.player->teleport({(f32)ox - 6, (f32)oy - 12}); g.look.hat = 3; run(g, argc > 2 ? atoi(argv[2]) : 40);
    g.cam = {(f32)ox - 8.f, (f32)oy - 6.f}; g.shake = 0;
    Canvas cv; g.render(cv);
    FILE* f = fopen(argc > 1 ? argv[1] : "part4.ppm", "wb"); fprintf(f, "P6\n%d %d\n255\n", cv.w, cv.h);
    for (int i = 0; i < cv.w * cv.h; ++i) fwrite(&cv.px[(size_t)i * 4], 1, 3, f); fclose(f);
    printf("%d materials shown\n", n);
}
