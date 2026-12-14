// Headless driver: runs the game with scripted input and writes PPM screenshots.
//   notia_headless --frames 600 --shots 100,300 --out shot --script "right:0-200;up:50-90;aim:380,120@0;fire:100-140"
#include "vampphysics/play/play.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace vampphysics::play;

struct Span { int key; int a, b; };
struct AimEv { int frame, x, y; };
struct IntEv { int frame, v; };

static void write_ppm(const std::string& path, const Canvas& c) {
    FILE* f = fopen(path.c_str(), "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", c.w, c.h);
    for (int i = 0; i < c.w * c.h; ++i) fwrite(&c.px[(size_t)i * 4], 1, 3, f);
    fclose(f);
}

int main(int argc, char** argv) {
    GameConfig cfg; int frames = 300; std::set<int> shots; std::string out = "shot", script;
    bool timing = false; float tpx = -1, tpy = -1; int wand = 0;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--frames") frames = atoi(next().c_str());
        else if (a == "--shots") { std::stringstream ss(next()); std::string t; while (std::getline(ss, t, ',')) shots.insert(atoi(t.c_str())); }
        else if (a == "--out") out = next();
        else if (a == "--script") script = next();
        else if (a == "--seed") cfg.seed = (unsigned)atoi(next().c_str());
        else if (a == "--threads") cfg.threads = atoi(next().c_str());
        else if (a == "--world") { std::string w = next(); sscanf(w.c_str(), "%dx%d", &cfg.world_w, &cfg.world_h); }
        else if (a == "--time") timing = true;
        else if (a == "--teleport") { std::string w = next(); sscanf(w.c_str(), "%f,%f", &tpx, &tpy); }
        else if (a == "--wand") wand = atoi(next().c_str());
    }
    static const std::map<std::string, Key> KEYS = {{"left", K_LEFT}, {"right", K_RIGHT}, {"up", K_UP}, {"down", K_DOWN}, {"fire", K_FIRE}, {"alt", K_ALT},
        {"build", K_BUILD}, {"custom", K_CUSTOM}, {"random", K_RANDOM}, {"debug", K_DEBUG}, {"respawn", K_RESPAWN}, {"1", K_1}, {"2", K_2}, {"3", K_3}, {"4", K_4},
        {"enter", K_ENTER}, {"save", K_SAVE}, {"load", K_LOAD}};
    std::vector<Span> spans; std::vector<AimEv> aims; aims.push_back({0, VIEW_W / 2 + 60, VIEW_H / 2});
    { std::stringstream ss(script); std::string t;
      while (std::getline(ss, t, ';')) {
        if (t.empty()) continue;
        size_t c = t.find(':'); std::string k = t.substr(0, c), rest = c == std::string::npos ? "" : t.substr(c + 1);
        if (k == "aim") { int x, y, f = 0; if (sscanf(rest.c_str(), "%d,%d@%d", &x, &y, &f) >= 2) aims.push_back({f, x, y}); }
        else if (KEYS.count(k)) { int a, b; if (sscanf(rest.c_str(), "%d-%d", &a, &b) == 2) spans.push_back({KEYS.at(k), a, b}); }
      } }
    auto t0 = std::chrono::steady_clock::now();
    Game game(cfg);
    auto t1 = std::chrono::steady_clock::now();
    if (timing) printf("world build: %.2fs (%dx%d, %zu enemies)\n", std::chrono::duration<double>(t1 - t0).count(), cfg.world_w, cfg.world_h, game.enemies.size());
    if (tpx >= 0) { game.player->teleport({tpx, tpy}); game.cam = {tpx - VIEW_W / 2.f, tpy - VIEW_H / 2.f - 10}; }
    game.cur_wand = wand;
    Canvas cv; Input in; double sim_t = 0, ren_t = 0;
    for (int f = 0; f <= frames; ++f) {
        for (auto& h : in.held) h = false;
        for (auto& s : spans) if (f >= s.a && f <= s.b) in.held[s.key] = true;
        for (auto& a : aims) if (f >= a.frame) { in.mx = a.x; in.my = a.y; }
        auto a0 = std::chrono::steady_clock::now();
        game.update(in);
        auto a1 = std::chrono::steady_clock::now();
        sim_t += std::chrono::duration<double, std::milli>(a1 - a0).count();
        if (shots.count(f)) {
            game.render(cv); char name[256]; snprintf(name, sizeof name, "%s_%04d.ppm", out.c_str(), f); write_ppm(name, cv);
            auto a2 = std::chrono::steady_clock::now(); ren_t += std::chrono::duration<double, std::milli>(a2 - a1).count();
            printf("frame %d: player (%.0f, %.0f) hp %.0f gold %d enemies %zu projectiles %zu fx %zu\n", f, game.player->pos.x, game.player->pos.y, game.player->health, game.gold, game.enemies.size(), game.projectiles.size(), game.fx.size());
        }
    }
    if (timing) printf("update avg %.2f ms/frame; render avg %.2f ms/shot (%zu shots)\n", sim_t / (frames + 1), shots.empty() ? 0.0 : ren_t / shots.size(), shots.size());
    if (timing) printf("in-game moving averages: sim+logic %.2f ms, render %.2f ms (this box has %u hardware thread(s))\n", game.ms_sim, game.ms_render, std::thread::hardware_concurrency());
    return 0;
}
