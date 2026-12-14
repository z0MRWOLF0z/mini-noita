#include "vampphysics/core.h"
#include "vampphysics/material.h"
#include "vampphysics/simulation.h"
#include "vampphysics/loom.h"
#include "vampphysics/renderer.h"
#include "vampphysics/vampcoder_api.h"
#include <cassert>
#include <iostream>

using namespace vampphysics;
using namespace vampphysics::loom;
using namespace vampphysics::api;

int main() {
    int passed = 0, failed = 0;

    // Test: material registration & lookup
    {
        MaterialSystem m;
        auto water = m.find_by_name("WATER");
        auto rock = m.find_by_name("ROCK");
        assert(water != MATERIAL_NONE); passed++;
        assert(rock != MATERIAL_NONE); passed++;
        assert(m.is_valid(water)); passed++;
        assert(!m.is_valid(MaterialId(255))); passed++;
        std::cout << "material lookup OK (water=" << (int)water << ", rock=" << (int)rock << ")\n";
    }

    // Test: reactions
    {
        MaterialSystem m;
        Reaction r{};
        assert(m.reaction_for(m.find_by_name("WATER"), m.find_by_name("FIRE"), r));
        assert(r.result == m.find_by_name("STEAM")); passed++;
        assert(m.reaction_for(m.find_by_name("FIRE"), m.find_by_name("WATER"), r));
        assert(r.result == m.find_by_name("STEAM")); passed++;
        std::cout << "reactions OK\n";
    }

    // Test: grid basic ops
    {
        Grid g(16, 16);
        assert(g.width() == 16); passed++;
        assert(g.height() == 16); passed++;
        Cell c{}; c.material = MaterialId(7);
        g.set_cell(5, 5, c);
        assert(g.cell(5, 5).material == MaterialId(7)); passed++;
        std::cout << "grid OK\n";
    }

    // Test: simulation step doesn't crash
    {
        Simulation sim(32, 32);
        sim.set_pixel(10, 10, sim.materials().find_by_name("WATER"), 20.0f);
        sim.set_pixel(10, 11, sim.materials().find_by_name("FIRE"), 600.0f);
        sim.step(1.0f / 60.0f);
        passed++;
        std::cout << "simulation step OK\n";
    }

    // Test: loom compose + register + run
    {
        Simulation sim(32, 32);
        loom::Loom loom(sim);
        auto cap = loom.compose("freeze water into ice", {});
        assert(cap.has_value()); passed++;
        loom.register_capsule(*cap);
        loom.registry().approve(cap->id);
        auto res = loom.run_capsule(*cap, 10);
        assert(res.success); passed++;
        std::cout << "loom compose/run OK\n";
    }

    // Test: VampCoder API
    {
        Simulation sim(32, 32);
        loom::Loom loom(sim);
        Renderer renderer(4);
        EngineAPI api(sim, loom, renderer);
        api.set_pixel(5, 5, sim.materials().find_by_name("ROCK"), 20.0f);
        auto pix = api.get_pixel(5, 5);
        assert(pix.material == sim.materials().find_by_name("ROCK")); passed++;
        auto wi = api.world_info();
        assert(wi.width == 32 && wi.height == 32); passed++;
        std::cout << "vampcoder API OK\n";
    }

    std::cout << "\nTests: " << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
