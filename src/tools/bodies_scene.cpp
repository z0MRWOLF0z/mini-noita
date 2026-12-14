// Headless demo of pixel rigid bodies: crates, discs, water, a blast.
//   notia_bodies <out_prefix> <frame> [frame ...]
#include "vampphysics/pixelbody.h"
#include "vampphysics/renderer.h"
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
using namespace vampphysics;
static void write_ppm(const std::string& path, const std::vector<u8>& rgba, int w, int h) {
    FILE* f = fopen(path.c_str(), "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; ++i) fwrite(&rgba[(size_t)i * 4], 1, 3, f);
    fclose(f);
}
int main(int argc, char** argv) {
    std::string prefix = argv[1]; std::set<int> want; int last = 0;
    for (int i = 2; i < argc; ++i) { int f = atoi(argv[i]); want.insert(f); last = std::max(last, f); }
    const int W = 200, H = 120;
    Simulation s(W, H);
    auto id = [&](const char* n) { return s.materials().find_by_name(n); };
    // terrain: floor with a ramp on the left and a water pool on the right
    for (int x = 0; x < W; ++x) { int top = 108; if (x < 60) top = 108 - (60 - x) / 2; s.fill_rect(x, top, x, H - 1, id("rock")); }
    s.fill_rect(120, 98, 122, 108, id("brickwork")); s.fill_rect(178, 98, 180, 108, id("brickwork"));
    s.fill_rect(123, 99, 177, 107, id("water"));
    PixelBodySystem pb(s);
    pb.spawn_rect(20, 10, 14, 10, id("wood"));
    pb.spawn_disc(50, 5, 7, id("rock"));
    pb.spawn_rect(80, 20, 18, 12, id("metal"));
    pb.spawn_rect(84, 0, 10, 10, id("brick"));
    pb.spawn_rect(140, 5, 12, 12, id("wood"));      // floats? (no buoyancy yet)
    pb.spawn_rect(100, 30, 24, 4, id("wood"));
    Renderer r(4);
    for (int f = 0; f <= last; ++f) {
        if (f == 220) { ExplosionDesc d; d.center = {85, 100}; d.radius = 14; d.power = 5; d.fire = 0.1f; s.explode(d); }
        if (want.count(f)) write_ppm(prefix + "_" + std::to_string(f) + ".ppm", r.render(s), W * 4, H * 4);
        s.advance();
    }
    printf("bodies: %zu\n", pb.body_count());
}
