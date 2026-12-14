// Headless scenario runner: builds a small world, runs the simulation and dumps
// PPM frames so mechanics can be inspected without a window.
//   notia_scenes <scene> <out_prefix> <frame> [frame ...]
#include "vampphysics/simulation.h"
#include "vampphysics/renderer.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <set>

using namespace vampphysics;

static void write_ppm(const std::string& path, const std::vector<u8>& rgba, int w, int h) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; ++i) fwrite(&rgba[(size_t)i * 4], 1, 3, f);
    fclose(f);
}

static void box(Simulation& s, int x0, int y0, int x1, int y1, MaterialId wall) {
    s.fill_rect(x0, y0, x1, y0, wall); s.fill_rect(x0, y1, x1, y1, wall);
    s.fill_rect(x0, y0, x0, y1, wall); s.fill_rect(x1, y0, x1, y1, wall);
}

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s scene prefix frames...\n", argv[0]); return 1; }
    std::string scene = argv[1], prefix = argv[2];
    std::set<int> want;
    int last = 0;
    for (int i = 3; i < argc; ++i) { int f = atoi(argv[i]); want.insert(f); last = std::max(last, f); }

    int W = 160, H = 100;
    if (scene == "bigfire") { W = 200; H = 120; }
    Simulation sim(W, H);
    if (const char* t = getenv("NOTIA_THREADS")) sim.set_threads(atoi(t));
    auto& M = sim.materials();
    auto id = [&](const char* n) { return M.find_by_name(n); };
    MaterialId rock = id("rock"), sand = id("sand"), water = id("water"), oil = id("oil"), acid = id("acid"),
               lava = id("lava"), wood = id("wood"), gp = id("gunpowder"), fire = id("fire");

    if (scene == "layers") {
        MaterialId brick = id("brickwork");
        for (int t = 0; t < 3; ++t) box(sim, 20 + t, 20 + t, 139 - t, 90 - t, brick);   // acid-proof 3px walls
        // drop everything in a heap at the top
        for (int y = 24; y < 34; ++y) for (int x = 30; x < 50; ++x) sim.set_pixel(x, y, sand);
        for (int y = 24; y < 40; ++y) for (int x = 55; x < 75; ++x) sim.set_pixel(x, y, water);
        for (int y = 24; y < 40; ++y) for (int x = 80; x < 100; ++x) sim.set_pixel(x, y, oil);
        for (int y = 24; y < 40; ++y) for (int x = 105; x < 125; ++x) sim.set_pixel(x, y, acid);
    } else if (scene == "pile") {
        sim.fill_rect(0, H - 3, W - 1, H - 1, rock);
        // continuous stream: handled in loop below
    } else if (scene == "fire") {
        sim.fill_rect(0, H - 4, W - 1, H - 1, rock);
        // wooden house + oil puddle + tree-ish stack
        sim.fill_rect(30, 60, 60, 95, wood);
        sim.fill_rect(34, 64, 56, 95, 0);
        sim.fill_rect(100, 90, 140, 95, oil);
        sim.fill_rect(95, 60, 99, 95, wood);
        sim.fill_rect(70, 91, 75, 95, water);
        for (int x = 28; x < 62; ++x) sim.set_pixel(x, 58, wood);
        sim.set_pixel(45, 94, fire);
    } else if (scene == "lavawater") {
        box(sim, 10, 30, 149, 95, rock);
        sim.fill_rect(12, 60, 70, 94, water);
        sim.fill_rect(80, 40, 140, 94, lava);
        sim.fill_rect(71, 31, 79, 94, 0);
        sim.fill_rect(71, 80, 79, 94, 0);
        // pour water on lava
        sim.fill_rect(100, 32, 110, 38, water);
    } else if (scene == "explosion") {
        sim.fill_rect(0, 70, W - 1, H - 1, rock);
        sim.fill_rect(40, 55, 80, 69, gp);
        sim.fill_rect(100, 60, 130, 69, sand);
        sim.fill_rect(140, 60, 150, 69, water);
        sim.fill_rect(20, 50, 25, 69, wood);
        sim.set_pixel(60, 56, fire);
        sim.ignite(60, 55);
    } else if (scene == "steam") {
        box(sim, 10, 20, 149, 95, rock);
        sim.fill_rect(12, 80, 147, 94, water);
        sim.fill_rect(60, 90, 90, 94, lava);
    } else if (scene == "bigfire") {
        sim.fill_rect(0, H - 4, W - 1, H - 1, rock);
        for (int k = 0; k < 6; ++k) sim.fill_rect(20 + k * 28, 70 - k * 2, 24 + k * 28, H - 5, wood);
        sim.fill_rect(20, 60, 190, 64, wood);
        sim.fill_rect(10, H - 8, 190, H - 5, oil);
        sim.ignite(22, 90);
        sim.set_pixel(15, H - 9, fire);
    }

    Renderer rend(4);
    for (int f = 0; f <= last; ++f) {
        if (scene == "pile") {
            for (int k = 0; k < 2; ++k) sim.set_pixel(80, 5 + k, sand);
        }
        if (scene == "steam" && f == 5) sim.fill_rect(60, 90, 90, 94, lava);
        if (want.count(f)) {
            auto img = rend.render(sim);
            write_ppm(prefix + "_" + std::to_string(f) + ".ppm", img, W * 4, H * 4);
        }
        sim.advance();
    }
    printf("done: %llu ticks, last frame updated %u cells in %u chunks, %u particles\n",
           (unsigned long long)sim.tick(), sim.stats().cells_updated, sim.stats().active_chunks, sim.stats().particles);
    return 0;
}
